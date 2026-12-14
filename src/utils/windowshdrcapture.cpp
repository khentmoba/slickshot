// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Flameshot Contributors

#include "windowshdrcapture.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFuture>
#include <QImage>
#include <QScreen>
#include <QThread>
#include <QtConcurrentRun>

#ifdef FLAMESHOT_DEBUG_CAPTURE
#include <QDebug>
#endif

#include <QtCore/qfloat16.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <iterator>
#include <map>
#include <mutex>
#include <new>
#include <optional>
#include <thread>
#include <vector>

#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_5.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl.h>

using Microsoft::WRL::ComPtr;

namespace {

// scRGB reference white: 1.0 is 80 nits
constexpr double kScRgbWhiteNits = 80.0;
// Longest wait for Desktop Duplication to deliver a desktop image
constexpr qint64 kFrameTimeoutMs = 500;
constexpr UINT kFramePollMs = 100;

// Warn-once per contention episode (audit 8): HDR mutex contention
// (the +5 s warm-up holds g_captureMutex) silently degraded the first
// capture to 8-bit GDI with no trace at normal verbosity. Warn at
// normal verbosity once per episode; the flag is reset when an HDR
// capture succeeds through the DXGI path, so a later episode warns
// again. Kept OUT of logFallback (review D5): every other fallback
// (rotated output, D3D11 failures, ...) must not consume the warning
// or print the misleading "contended" message.
static std::atomic<bool> g_hdrContentionWarned{ false };

void logHdrContention()
{
    if (!g_hdrContentionWarned.exchange(true)) {
        qWarning().nospace()
          << "Windows HDR capture contended (warm-up in progress); "
             "falling back to GDI for this capture.";
    }
}

void logFallback(const char* reason, HRESULT hr = S_OK)
{
#ifdef FLAMESHOT_DEBUG_CAPTURE
    qDebug().nospace() << "Windows HDR capture failed, using GDI: " << reason
                       << " (hr=0x" << Qt::hex << static_cast<quint64>(hr)
                       << Qt::dec;
#else
    Q_UNUSED(reason)
    Q_UNUSED(hr)
#endif
}

HMONITOR monitorFor(QScreen* screen)
{
    if (!screen) {
        return nullptr;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    auto* windowsScreen =
      screen->nativeInterface<QNativeInterface::QWindowsScreen>();
    return windowsScreen ? windowsScreen->handle() : nullptr;
#else
    // No native monitor handle before Qt 6.7: keep the GDI capture
    Q_UNUSED(screen)
    return nullptr;
#endif
}

template<typename T>
LONG getDeviceInfo(T& info,
                   DISPLAYCONFIG_DEVICE_INFO_TYPE type,
                   const LUID& adapterId,
                   UINT32 id)
{
    info.header.type = type;
    info.header.size = static_cast<LONG>(sizeof(T));
    info.header.adapterId = adapterId;
    info.header.id = id;
    return DisplayConfigGetDeviceInfo(&info.header);
}

// Returns the monitor's SDR white level in nits when Windows reports
// advanced color as enabled for it, or 0.0 for a successful probe on a
// non-HDR monitor. Returns std::nullopt when any DisplayConfig query fails
// (a transient probe failure the caller must not cache as an SDR verdict).
// Only DisplayConfig is used here, so SDR monitors never touch DXGI.
std::optional<double> advancedColorSdrWhiteNits(
  const MONITORINFOEXW& monitorInfo)
{
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(
          QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,
                           &pathCount,
                           paths.data(),
                           &modeCount,
                           modes.data(),
                           nullptr) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    paths.resize(pathCount);

    for (const DISPLAYCONFIG_PATH_INFO& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        if (getDeviceInfo(source,
                          DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,
                          path.sourceInfo.adapterId,
                          path.sourceInfo.id) != ERROR_SUCCESS) {
            return std::nullopt;
        }
        if (std::wcscmp(source.viewGdiDeviceName, monitorInfo.szDevice) != 0) {
            continue;
        }

        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color = {};
        const LONG colorResult =
          getDeviceInfo(color,
                        DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,
                        path.targetInfo.adapterId,
                        path.targetInfo.id);
        if (colorResult != ERROR_SUCCESS) {
            return std::nullopt;
        }
        if (!color.advancedColorEnabled) {
            return 0.0;
        }

        // SDRWhiteLevel is a multiplier of 80 nits, scaled by 1000. A zero
        // level would divide by zero later, so it keeps the GDI capture; any
        // other ULONG value gives a finite, positive number of nits.
        DISPLAYCONFIG_SDR_WHITE_LEVEL white = {};
        if (getDeviceInfo(white,
                          DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL,
                          path.targetInfo.adapterId,
                          path.targetInfo.id) != ERROR_SUCCESS ||
            white.SDRWhiteLevel == 0) {
            return std::nullopt;
        }
        return white.SDRWhiteLevel / 1000.0 * kScRgbWhiteNits;
    }
    // No active path matched this monitor (e.g. a transient
    // QueryDisplayConfig race during a display change). That is not a
    // confirmed SDR verdict, so report a transient failure: the caller
    // falls back to GDI without caching and re-probes on the next capture.
    return std::nullopt;
}

// Finds the DXGI output driving the monitor, and the adapter it belongs to:
// Desktop Duplication needs a device created on that adapter.
bool findOutput(HMONITOR monitor,
                ComPtr<IDXGIAdapter1>& adapter,
                ComPtr<IDXGIOutput>& output)
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        return false;
    }
    for (UINT a = 0;
         SUCCEEDED(factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()));
         ++a) {
        for (UINT o = 0; SUCCEEDED(
               adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()));
             ++o) {
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
                return true;
            }
        }
    }
    return false;
}

// Precomputed 64 KB lookup table mapping raw IEEE 754 binary16 bits directly
// to 8-bit sRGB for a given SDR white level.
struct ScRgbToSrgbLut
{
    double sdrWhiteNits = 0.0;
    std::array<quint8, 65536> table{};
};

// A small entry is retained per monitor. Current display metadata is
// checked before reusing its device, duplication, staging texture, and LUT.
struct CaptureCache
{
    HMONITOR monitor = nullptr;
    MONITORINFOEXW monitorInfo{};
    DXGI_OUTPUT_DESC1 outputDesc{};
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput6> output;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> staging;
    UINT stagingWidth = 0;
    UINT stagingHeight = 0;
    DXGI_FORMAT stagingFormat = DXGI_FORMAT_UNKNOWN;
    // Shared so carrying a frame out of the capture lock does not copy the
    // 64 KB table per grab; rebuilt (replace) when the SDR white level
    // changes, never mutated in place afterwards.
    std::shared_ptr<const ScRgbToSrgbLut> lut =
      std::make_shared<const ScRgbToSrgbLut>();
};

std::map<HMONITOR, CaptureCache> g_captureCaches;
std::mutex g_captureMutex;
std::once_flag g_cleanupRegistered;

// Cached DisplayConfig verdict per monitor: probing costs two
// DisplayConfigGetDeviceInfo calls, which SDR monitors would otherwise pay
// on every capture. Keyed by HMONITOR; dropped on display changes via
// invalidateHdrCache() and pruned when a monitor disappears.
std::map<HMONITOR, double> g_hdrWhiteNitsByMonitor;

// Set by invalidateHdrCache() when the display-change clear could not take
// g_captureMutex (warm-up holding it across captureOutput). grabScreen /
// warmUpMonitor consume it under the lock on their next verdict read and
// clear the map + flag there, so a missed invalidation during a lock hold
// cannot permanently pin a stale verdict (pruneRemovedOutputs only drops
// disconnected monitors, never a still-connected one).
std::atomic<bool> g_hdrVerdictInvalidationPending{ false };

void cleanupCaptureCaches()
{
    std::lock_guard<std::mutex> lock(g_captureMutex);
    g_captureCaches.clear();
    g_hdrWhiteNitsByMonitor.clear();
}

void ensureCleanupRegistered()
{
    if (QCoreApplication::instance() != nullptr) {
        std::call_once(g_cleanupRegistered,
                       []() { qAddPostRoutine(cleanupCaptureCaches); });
    }
}

// Called with g_captureMutex held.
void pruneRemovedOutputs()
{
    for (auto it = g_captureCaches.begin(); it != g_captureCaches.end();) {
        MONITORINFO info{};
        info.cbSize = static_cast<DWORD>(sizeof(info));
        if (!GetMonitorInfoW(it->first, &info)) {
            it = g_captureCaches.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = g_hdrWhiteNitsByMonitor.begin();
         it != g_hdrWhiteNitsByMonitor.end();) {
        MONITORINFO info{};
        info.cbSize = static_cast<DWORD>(sizeof(info));
        if (!GetMonitorInfoW(it->first, &info)) {
            it = g_hdrWhiteNitsByMonitor.erase(it);
        } else {
            ++it;
        }
    }
}

bool sameDesktopCoordinates(const RECT& a, const RECT& b)
{
    return EqualRect(&a, &b) != FALSE;
}

// Windows also reports advanced color for SDR monitors with automatic color
// management; only HDR uses the G2084/P2020 color space. Rotated outputs are
// delivered unrotated by Desktop Duplication, so they keep the GDI capture.
bool isCapturableHdrOutput(const DXGI_OUTPUT_DESC1& outputDesc)
{
    if (outputDesc.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
        return false;
    }
    if (outputDesc.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
        outputDesc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED) {
        logFallback("rotated output");
        return false;
    }
    return true;
}

bool duplicateOutput(CaptureCache& cache)
{
    // B8G8R8A8_UNORM must always be offered; only FP16 frames are used
    const DXGI_FORMAT formats[] = { DXGI_FORMAT_R16G16B16A16_FLOAT,
                                    DXGI_FORMAT_B8G8R8A8_UNORM };
    const HRESULT hr = cache.output->DuplicateOutput1(
      cache.device.Get(),
      0,
      static_cast<UINT>(std::size(formats)),
      formats,
      cache.duplication.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        logFallback("DuplicateOutput1", hr);
        return false;
    }
    return true;
}

bool createDeviceAndDuplication(CaptureCache& cache)
{
    const HRESULT hr = D3D11CreateDevice(cache.adapter.Get(),
                                         D3D_DRIVER_TYPE_UNKNOWN,
                                         nullptr,
                                         0,
                                         nullptr,
                                         0,
                                         D3D11_SDK_VERSION,
                                         cache.device.GetAddressOf(),
                                         nullptr,
                                         cache.context.GetAddressOf());
    if (FAILED(hr)) {
        logFallback("D3D11CreateDevice", hr);
        return false;
    }
    return duplicateOutput(cache);
}

// sRGB transfer function (IEC 61966-2-1) to 8 bits, indexed by the linear
// 0..1 value in 1/65535 steps
const std::vector<quint8>& srgbEncodingTable()
{
    static const std::vector<quint8> table = [] {
        std::vector<quint8> values(65536);
        for (size_t i = 0; i < values.size(); ++i) {
            const double l = static_cast<double>(i) / 65535.0;
            const double v = l <= 0.0031308
                               ? 12.92 * l
                               : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
            values[i] = static_cast<quint8>(qBound(0, qRound(v * 255.0), 255));
        }
        return values;
    }();
    return table;
}

void ensureScRgbToSrgbLut(ScRgbToSrgbLut& lut, double sdrWhiteNits)
{
    if (lut.sdrWhiteNits == sdrWhiteNits) {
        return;
    }

    const double sdrWhiteScale = sdrWhiteNits / kScRgbWhiteNits;
    const float inverseSdrWhiteScale = static_cast<float>(1.0 / sdrWhiteScale);
    const quint8* srgb = srgbEncodingTable().data();

    std::vector<quint16> rawBits(65536);
    std::vector<float> floats(65536);
    for (size_t i = 0; i < 65536; ++i) {
        rawBits[i] = static_cast<quint16>(i);
    }
    qFloatFromFloat16(floats.data(),
                      reinterpret_cast<const qfloat16*>(rawBits.data()),
                      rawBits.size());

    // Clamps to [0, 1]: negative (out of gamut) values and NaN become 0,
    // values above SDR white (including infinity) become 1.
    for (size_t i = 0; i < 65536; ++i) {
        const float normalized = floats[i] * inverseSdrWhiteScale;
        const float linear = normalized > 0.0f ? qMin(normalized, 1.0f) : 0.0f;
        lut.table[i] = srgb[static_cast<int>(linear * 65535.0f + 0.5f)];
    }
    lut.sdrWhiteNits = sdrWhiteNits;
}

// Converts the captured FP16 scRGB desktop image to 8-bit sRGB using a
// precomputed 64 KB FP16->sRGB8 LUT. Values are normalized so that the
// monitor's SDR white level becomes 1.0, keeping SDR content looking as it
// does on screen, and anything brighter than SDR white is clipped.
void convertRows(const uchar* bits,
                 qsizetype bytesPerLine,
                 int width,
                 int yBegin,
                 int yEnd,
                 const quint8* lutData,
                 QImage& image)
{
    for (int y = yBegin; y < yEnd; ++y) {
        // Rows are bytesPerLine apart, which may exceed width * 8 bytes
        const auto* src = reinterpret_cast<const quint16*>(
          bits + static_cast<qsizetype>(y) * bytesPerLine);
        auto* out = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const quint16* px = src + static_cast<size_t>(x) * 4;
            // qRgb() is opaque; the desktop alpha channel is not used
            out[x] = qRgb(lutData[px[0]], lutData[px[1]], lutData[px[2]]);
        }
    }
}

// Persistent pool for the row-band conversion: spawning idealThreadCount()
// thread objects per capture cost more than the conversion saved on small
// frames, and churns thread handles. Bands are disjoint row ranges of a
// read-only source and a private output image, so tasks need no locks.
struct BandContext
{
    const uchar* bits = nullptr;
    qsizetype bytesPerLine = 0;
    int width = 0;
    const quint8* lutData = nullptr;
    QImage* image = nullptr;
};

// Runs one band on the calling thread; shared by the pool tasks and the
// single-threaded fallback below.
void convertBand(const BandContext& ctx, int yBegin, int yEnd)
{
    convertRows(ctx.bits,
                ctx.bytesPerLine,
                ctx.width,
                yBegin,
                yEnd,
                ctx.lutData,
                *ctx.image);
}

QImage convertScRgbToSdrWithLut(const uchar* bits,
                                qsizetype bytesPerLine,
                                int width,
                                int height,
                                const ScRgbToSrgbLut& lut)
{
    if (!bits || width <= 0 || height <= 0) {
        return {};
    }
    QImage image(width, height, QImage::Format_RGB32);
    if (image.isNull()) {
        return {};
    }

    const quint8* lutData = lut.table.data();
    const int threads = QThread::idealThreadCount();
    const int pixels = width * height;
    // Per-thread pixel budget: below ~512K pixels per worker the
    // spawn/join cost of fresh std::threads exceeds the parallel win on
    // the hotkey activation path (the old fixed 262144-pixel gate paid
    // thread creation for barely-above-threshold HDR captures).
    if (threads <= 1 || pixels < threads * 512 * 1024) {
        convertRows(bits, bytesPerLine, width, 0, height, lutData, image);
        return image;
    }

    // Parallelize by row bands on the persistent pool. The LUT is read-only
    // and each band writes disjoint rows, so no synchronization is needed.
    // Blocking the caller only for the conversion (mutex already released)
    // keeps HDR capture latency off the activation path as much as possible.
    struct Band
    {
        int yBegin = 0;
        int yEnd = 0;
    };
    std::vector<Band> bands;
    bands.reserve(static_cast<size_t>(threads));
    for (int t = 0; t < threads; ++t) {
        const int y0 = height * t / threads;
        const int y1 = height * (t + 1) / threads;
        if (y1 > y0) {
            bands.push_back({ y0, y1 });
        }
    }
    if (bands.size() <= 1) {
        convertRows(bits, bytesPerLine, width, 0, height, lutData, image);
        return image;
    }
    BandContext ctx;
    ctx.bits = bits;
    ctx.bytesPerLine = bytesPerLine;
    ctx.width = width;
    ctx.lutData = lutData;
    ctx.image = &image;
    // Queue all but the first band so the caller contributes one band of work
    // itself; the pool is shared (QThreadPool::globalInstance()) but each
    // band is independent, so no ordering is required between completions.
    // QtConcurrent::run on the global pool keeps this off the GUI thread
    // without spawning threads per capture.
    std::vector<QFuture<void>> pending;
    pending.reserve(bands.size() - 1);
    for (size_t i = 1; i < bands.size(); ++i) {
        const Band band = bands[i];
        pending.push_back(QtConcurrent::run(
          [ctx, band]() { convertBand(ctx, band.yBegin, band.yEnd); }));
    }
    convertBand(ctx, bands[0].yBegin, bands[0].yEnd);
    for (auto& future : pending) {
        future.waitForFinished();
    }
    return image;
}

} // namespace

QImage WindowsHdrCapture::convertScRgbToSdr(const uchar* bits,
                                            qsizetype bytesPerLine,
                                            int width,
                                            int height,
                                            double sdrWhiteNits)
{
    if (!bits || width <= 0 || height <= 0 || sdrWhiteNits <= 0.0 ||
        !std::isfinite(sdrWhiteNits)) {
        return {};
    }
    // Audit: build the LUT under its own mutex, then convert unlocked
    // from a shared_ptr snapshot. The previous implementation held the
    // mutex across the whole conversion, serializing the row-band
    // parallelism. Mirrors the live grabScreen path.
    static std::mutex s_lutMutex;
    static std::shared_ptr<const ::ScRgbToSrgbLut> s_lut =
      std::make_shared<const ::ScRgbToSrgbLut>();
    std::shared_ptr<const ::ScRgbToSrgbLut> lut;
    {
        std::lock_guard<std::mutex> lock(s_lutMutex);
        if (s_lut->sdrWhiteNits != sdrWhiteNits) {
            auto built = std::make_shared<::ScRgbToSrgbLut>();
            ensureScRgbToSrgbLut(*built, sdrWhiteNits);
            s_lut = built;
        }
        lut = s_lut;
    }
    return convertScRgbToSdrWithLut(bits, bytesPerLine, width, height, *lut);
}

namespace {

// One acquired frame copied into CPU memory. The LUT conversion runs after
// the caller releases g_captureMutex, so it never serialises other grabs.
struct CapturedFrame
{
    std::vector<uchar> fp16;
    size_t rowBytes = 0;
    int width = 0;
    int height = 0;
    std::shared_ptr<const ScRgbToSrgbLut> lut;
};

// Grabs one desktop frame through the cached duplication. The caller owns
// retry and fallback decisions so a successful retry does not log a fallback.
struct CaptureAttempt
{
    CapturedFrame frame;
    const char* failureReason = nullptr;
    HRESULT hr = S_OK;
    bool failed() const { return failureReason != nullptr; }
};

CaptureAttempt captureOutput(CaptureCache& cache,
                             const DXGI_OUTPUT_DESC1& outputDesc,
                             double sdrWhiteNits,
                             bool reusedDuplication)
{
    // A frame may carry only a mouse pointer update (LastPresentTime == 0);
    // wait for one that carries the desktop image. A reused duplication with
    // no new desktop image is restarted once to obtain a current first frame.
    ComPtr<IDXGIResource> resource;
    DXGI_OUTDUPL_FRAME_INFO frameInfo{};
    QElapsedTimer waited;
    waited.start();
    const qint64 timeoutMs = reusedDuplication ? 0 : kFrameTimeoutMs;
    const UINT pollMs = reusedDuplication ? 0 : kFramePollMs;
    HRESULT hr;
    for (;;) {
        hr = cache.duplication->AcquireNextFrame(
          pollMs, &frameInfo, resource.ReleaseAndGetAddressOf());
        if (SUCCEEDED(hr)) {
            if (frameInfo.LastPresentTime.QuadPart != 0) {
                break;
            }
            hr = cache.duplication->ReleaseFrame();
            if (FAILED(hr)) {
                return { {}, "ReleaseFrame", hr };
            }
        } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) {
            return { {}, "AcquireNextFrame", hr };
        }
        if (waited.elapsed() >= timeoutMs) {
            return { {}, "no desktop frame", DXGI_ERROR_WAIT_TIMEOUT };
        }
    }

    // Copy the frame to a cached CPU-readable staging texture and release it
    // right away
    const auto width = static_cast<UINT>(outputDesc.DesktopCoordinates.right -
                                         outputDesc.DesktopCoordinates.left);
    const auto height = static_cast<UINT>(outputDesc.DesktopCoordinates.bottom -
                                          outputDesc.DesktopCoordinates.top);
    ComPtr<ID3D11Texture2D> frame;
    D3D11_TEXTURE2D_DESC frameDesc{};
    hr = resource.As(&frame);
    if (SUCCEEDED(hr)) {
        frame->GetDesc(&frameDesc);
    }
    const bool usable = SUCCEEDED(hr) &&
                        frameDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
                        frameDesc.Width == width && frameDesc.Height == height;
    if (usable) {
        if (!cache.staging || cache.stagingWidth != frameDesc.Width ||
            cache.stagingHeight != frameDesc.Height ||
            cache.stagingFormat != frameDesc.Format) {
            cache.staging.Reset();
            cache.stagingWidth = 0;
            cache.stagingHeight = 0;
            cache.stagingFormat = DXGI_FORMAT_UNKNOWN;

            D3D11_TEXTURE2D_DESC stagingDesc = frameDesc;
            stagingDesc.MipLevels = 1;
            stagingDesc.ArraySize = 1;
            stagingDesc.SampleDesc = { 1, 0 };
            stagingDesc.Usage = D3D11_USAGE_STAGING;
            stagingDesc.BindFlags = 0;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            stagingDesc.MiscFlags = 0;
            hr = cache.device->CreateTexture2D(
              &stagingDesc, nullptr, cache.staging.GetAddressOf());
            if (SUCCEEDED(hr)) {
                cache.stagingWidth = frameDesc.Width;
                cache.stagingHeight = frameDesc.Height;
                cache.stagingFormat = frameDesc.Format;
            }
        }
        if (SUCCEEDED(hr) && cache.staging) {
            cache.context->CopyResource(cache.staging.Get(), frame.Get());
        }
    }
    // The desktop image must not be referenced once the frame is released
    frame.Reset();
    resource.Reset();
    const HRESULT releaseHr = cache.duplication->ReleaseFrame();
    if (FAILED(releaseHr)) {
        return { {}, "ReleaseFrame", releaseHr };
    }
    if (!usable) {
        return { {}, "frame is not FP16 or has an unexpected size", hr };
    }
    if (FAILED(hr) || !cache.staging) {
        return { {}, "staging texture", hr };
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = cache.context->Map(cache.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        return { {}, "Map", hr };
    }
    // Audit: width/height come from the DXGI output description. At 8K
    // the FP16 copy alone is ~265 MB (plus the staging texture and the
    // converted image); std::vector::resize throwing bad_alloc here was
    // uncaught and terminated the process on the GUI capture path
    // instead of taking the GDI fallback every other HDR failure uses.
    // Reject implausible frames up front (a >512 MB FP16 copy cannot be
    // a real desktop) and guard the allocation, returning failure.
    constexpr size_t kMaxFp16FrameBytes = 512u * 1024u * 1024u;
    constexpr UINT kMaxFrameDimension = 32768;
    if (width == 0 || height == 0 || width > kMaxFrameDimension ||
        height > kMaxFrameDimension) {
        cache.context->Unmap(cache.staging.Get(), 0);
        return { {}, "implausible frame dimensions", E_FAIL };
    }
    const size_t rowBytes = static_cast<size_t>(width) * 4 * sizeof(quint16);
    // Division-based overflow check (height == 0 handled above).
    if (rowBytes > kMaxFp16FrameBytes / static_cast<size_t>(height)) {
        cache.context->Unmap(cache.staging.Get(), 0);
        return { {}, "frame exceeds FP16 size cap", E_FAIL };
    }
    // Copy the mapped FP16 rows out while the caller holds the lock; the
    // per-pixel LUT conversion happens after the lock is released.
    CapturedFrame captured;
    captured.width = static_cast<int>(width);
    captured.height = static_cast<int>(height);
    captured.rowBytes = rowBytes;
    try {
        captured.fp16.resize(captured.rowBytes * static_cast<size_t>(height));
    } catch (const std::bad_alloc&) {
        cache.context->Unmap(cache.staging.Get(), 0);
        return { {}, "FP16 frame allocation failed", E_OUTOFMEMORY };
    }
    for (UINT y = 0; y < height; ++y) {
        const uchar* srcRow = reinterpret_cast<const uchar*>(mapped.pData) +
                              static_cast<size_t>(y) * mapped.RowPitch;
        std::memcpy(captured.fp16.data() +
                      static_cast<size_t>(y) * captured.rowBytes,
                    srcRow,
                    captured.rowBytes);
    }
    cache.context->Unmap(cache.staging.Get(), 0);
    // Reuse the persistent per-monitor LUT; ensureScRgbToSrgbLut rebuilds it
    // into a fresh shared table only when the level changed, so the frame
    // carries a refcount bump instead of a 64 KB copy.
    if (!cache.lut || cache.lut->sdrWhiteNits != sdrWhiteNits) {
        auto lut = std::make_shared<ScRgbToSrgbLut>();
        ensureScRgbToSrgbLut(*lut, sdrWhiteNits);
        cache.lut = std::move(lut);
    }
    captured.lut = cache.lut;
    if (captured.fp16.empty()) {
        return { {}, "frame copy", S_OK };
    }
    return { std::move(captured), nullptr, S_OK };
}

bool prepareOutput(CaptureCache& cache,
                   HMONITOR monitor,
                   const MONITORINFOEXW& monitorInfo,
                   DXGI_OUTPUT_DESC1& outputDesc)
{
    if (cache.duplication.Get() != nullptr && cache.monitor == monitor &&
        std::wcscmp(cache.monitorInfo.szDevice, monitorInfo.szDevice) == 0 &&
        sameDesktopCoordinates(cache.monitorInfo.rcMonitor,
                               monitorInfo.rcMonitor) &&
        SUCCEEDED(cache.device->GetDeviceRemovedReason()) &&
        SUCCEEDED(cache.output->GetDesc1(&outputDesc)) &&
        outputDesc.Monitor == monitor &&
        sameDesktopCoordinates(cache.outputDesc.DesktopCoordinates,
                               outputDesc.DesktopCoordinates) &&
        outputDesc.Rotation == cache.outputDesc.Rotation &&
        outputDesc.ColorSpace == cache.outputDesc.ColorSpace) {
        return true;
    }

    cache = CaptureCache{};
    ComPtr<IDXGIOutput> output;
    if (!findOutput(monitor, cache.adapter, output) ||
        FAILED(output.As(&cache.output)) ||
        FAILED(cache.output->GetDesc1(&outputDesc))) {
        cache = CaptureCache{};
        logFallback("no DXGI output for the monitor");
        return false;
    }
    cache.monitor = monitor;
    cache.monitorInfo = monitorInfo;
    cache.outputDesc = outputDesc;
    return true;
}

} // namespace

QPixmap WindowsHdrCapture::grabScreen(QScreen* screen)
{
    if (!screen) {
        return {};
    }

    const HMONITOR monitor = monitorFor(screen);
    if (!monitor) {
        return {};
    }

    // Stage 1: DisplayConfig. SDR monitors stop here and keep the GDI path.
    // The verdict is cached per monitor (see g_hdrWhiteNitsByMonitor) so SDR
    // monitors do not pay two DisplayConfig queries on every capture.
    double sdrWhiteNits = 0.0;
    bool haveVerdict = false;
    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = static_cast<DWORD>(sizeof(monitorInfo));
    {
        // try_lock: the background warm-up holds this mutex across
        // captureOutput; blocking here would stall the GUI capture for
        // its remainder. On contention, fall back to GDI for this capture.
        std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            logHdrContention();
            return {};
        }
        if (g_hdrVerdictInvalidationPending.exchange(false)) {
            g_hdrWhiteNitsByMonitor.clear();
            g_captureCaches.clear();
        }
        const auto cached = g_hdrWhiteNitsByMonitor.find(monitor);
        if (cached != g_hdrWhiteNitsByMonitor.end()) {
            sdrWhiteNits = cached->second;
            haveVerdict = true;
        }
    }
    if (!haveVerdict) {
        if (!GetMonitorInfoW(monitor, &monitorInfo)) {
            // Monitor could not be identified; do not cache a verdict.
            return {};
        }
        const auto probed = advancedColorSdrWhiteNits(monitorInfo);
        if (!probed.has_value()) {
            // Transient probe failure: fall back to GDI without caching, so
            // the next capture re-probes instead of pinning this monitor to
            // the SDR path until the next display change.
            return {};
        }
        sdrWhiteNits = probed.value();
        {
            // Skip the cache write on contention; the next capture redoes
            // the (cheap) probe path rather than blocking behind warm-up.
            // Also discard the probed value when a display-change
            // invalidation landed between probe and write: caching it
            // would overwrite the fresh clear with a pre-change verdict.
            std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
            if (lock.owns_lock() && !g_hdrVerdictInvalidationPending.load()) {
                g_hdrWhiteNitsByMonitor[monitor] = sdrWhiteNits;
                pruneRemovedOutputs();
            }
        }
    } else if (!GetMonitorInfoW(monitor, &monitorInfo)) {
        return {};
    }

    if (sdrWhiteNits <= 0.0) {
        // Skip the cache erase on contention for the same reason; it is
        // redone on the next SDR capture.
        std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            pruneRemovedOutputs();
            g_captureCaches.erase(monitor);
        }
        return {};
    }

    // A duplication and its immediate context cannot be used concurrently.
    // Keep the lock through acquisition and the FP16 readback copy only;
    // the LUT conversion below runs after the lock is released.
    //
    // try_lock, never block: the background HDR warm-up (daemon start + 5 s)
    // holds this mutex across up to two 500 ms captureOutput attempts. A
    // blocking lock here would stall the GUI thread for the remainder of
    // that no-op warm-up -- exactly the first-capture latency the warm-up
    // exists to remove. On contention, return null so the caller falls
    // back to the GDI grab for this one capture.
    ensureCleanupRegistered();
    CaptureAttempt attempt;
    {
        std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            logHdrContention();
            return {};
        }
        // Drop unplugged outputs so an old HMONITOR cannot retain GPU
        // resources.
        pruneRemovedOutputs();
        CaptureCache& cache = g_captureCaches[monitor];
        DXGI_OUTPUT_DESC1 outputDesc{};
        if (!prepareOutput(cache, monitor, monitorInfo, outputDesc)) {
            return {};
        }
        const bool reusedDuplication = cache.duplication.Get() != nullptr;

        // Stage 2: DXGI confirms the output is in HDR mode
        if (!isCapturableHdrOutput(outputDesc) ||
            (!reusedDuplication && !createDeviceAndDuplication(cache))) {
            cache = CaptureCache{};
            return {};
        }

        attempt =
          captureOutput(cache, outputDesc, sdrWhiteNits, reusedDuplication);
        if (attempt.failed() && reusedDuplication) {
            bool ready;
            if (attempt.hr == DXGI_ERROR_WAIT_TIMEOUT) {
                // A still desktop has no new frame on a persistent duplication.
                // Restart just the duplication in that case, retaining the
                // device.
                cache.duplication.Reset();
                ready = duplicateOutput(cache);
            } else {
                // Access lost, device removed and similar: rebuild everything
                cache = CaptureCache{};
                ready =
                  prepareOutput(cache, monitor, monitorInfo, outputDesc) &&
                  isCapturableHdrOutput(outputDesc) &&
                  createDeviceAndDuplication(cache);
            }
            if (!ready) {
                cache = CaptureCache{};
                return {};
            }
            attempt = captureOutput(cache, outputDesc, sdrWhiteNits, false);
        }
        if (attempt.failed()) {
            logFallback(attempt.failureReason, attempt.hr);
            cache = CaptureCache{};
            return {};
        }
    }

    // Lock released: convert the copied FP16 frame without serialising
    // concurrent grabs behind g_captureMutex. The conversion's own band
    // parallelism already runs off-thread (convertScRgbToSdrWithLut queues
    // bands on the global pool and only joins them here); keeping this
    // synchronous preserves every ScreenGrabber caller's contract (they
    // need the pixmap immediately to position the overlay). The remaining
    // activation-path cost is the DXGI frame wait, already mitigated by
    // the daemon warm-up (a ready duplication waits 0 ms).
    // Audit (P3): time the join under FLAMESHOT_DEBUG_CAPTURE so a 4K HDR
    // monitor can measure whether the synchronous conversion exceeds
    // ~30 ms on target hardware before any overlay-first redesign is
    // considered. Zero cost in release builds.
#if defined(FLAMESHOT_DEBUG_CAPTURE)
    QElapsedTimer convertTimer;
    convertTimer.start();
#endif
    const QImage image =
      convertScRgbToSdrWithLut(attempt.frame.fp16.data(),
                               static_cast<qsizetype>(attempt.frame.rowBytes),
                               attempt.frame.width,
                               attempt.frame.height,
                               *attempt.frame.lut);
#if defined(FLAMESHOT_DEBUG_CAPTURE)
    qDebug().nospace() << "Windows HDR LUT conversion: "
                       << convertTimer.elapsed() << " ms ("
                       << attempt.frame.width << "x" << attempt.frame.height
                       << ")";
#endif
    if (image.isNull()) {
        return {};
    }
    // HDR path succeeded: clear the contention warn-once so a later
    // contention episode warns again (review D5).
    g_hdrContentionWarned.store(false);
    QPixmap pixmap = QPixmap::fromImage(image);
    // Same device pixel ratio as QScreen::grabWindow() gives a full screen grab
    pixmap.setDevicePixelRatio(screen->devicePixelRatio());
    return pixmap;
}

HMONITOR WindowsHdrCapture::monitorHandleFor(QScreen* screen)
{
    return monitorFor(screen);
}

void WindowsHdrCapture::warmUpMonitor(HMONITOR monitor)
{
    if (!monitor) {
        return;
    }

    // Same DisplayConfig probe as grabScreen(): SDR monitors stop here and
    // never warm a duplication. The verdict cache is shared with grabScreen.
    double sdrWhiteNits = 0.0;
    bool haveVerdict = false;
    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = static_cast<DWORD>(sizeof(monitorInfo));
    {
        std::lock_guard<std::mutex> lock(g_captureMutex);
        if (g_hdrVerdictInvalidationPending.exchange(false)) {
            g_hdrWhiteNitsByMonitor.clear();
            g_captureCaches.clear();
        }
        const auto cached = g_hdrWhiteNitsByMonitor.find(monitor);
        if (cached != g_hdrWhiteNitsByMonitor.end()) {
            sdrWhiteNits = cached->second;
            haveVerdict = true;
        }
    }
    if (!haveVerdict) {
        if (!GetMonitorInfoW(monitor, &monitorInfo)) {
            return;
        }
        const auto probed = advancedColorSdrWhiteNits(monitorInfo);
        if (!probed.has_value()) {
            return;
        }
        sdrWhiteNits = probed.value();
        std::lock_guard<std::mutex> lock(g_captureMutex);
        // Discard the probed value if a display-change invalidation
        // landed between probe and write (same stale-write race as the
        // grabScreen path): the next verdict read consumes the flag,
        // clears the caches, and re-probes.
        if (!g_hdrVerdictInvalidationPending.load()) {
            g_hdrWhiteNitsByMonitor[monitor] = sdrWhiteNits;
            pruneRemovedOutputs();
        }
    } else if (!GetMonitorInfoW(monitor, &monitorInfo)) {
        return;
    }
    if (sdrWhiteNits <= 0.0) {
        std::lock_guard<std::mutex> lock(g_captureMutex);
        pruneRemovedOutputs();
        g_captureCaches.erase(monitor);
        return;
    }

    ensureCleanupRegistered();
    {
        // Audit P8: try_lock, never block. The warm-up holds this mutex
        // across captureOutput() (up to 500 ms per attempt plus a retry);
        // a real capture hitting the same mutex on the hotkey path would
        // stall for exactly the first-capture latency the warm-up exists
        // to remove. If busy, skip this monitor -- the real capture path
        // will warm it when it gets there.
        std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return;
        }
        pruneRemovedOutputs();
        CaptureCache& cache = g_captureCaches[monitor];
        DXGI_OUTPUT_DESC1 outputDesc{};
        if (!prepareOutput(cache, monitor, monitorInfo, outputDesc)) {
            return;
        }
        const bool reusedDuplication = cache.duplication.Get() != nullptr;
        if (!isCapturableHdrOutput(outputDesc) ||
            (!reusedDuplication && !createDeviceAndDuplication(cache))) {
            cache = CaptureCache{};
            return;
        }
        CaptureAttempt attempt =
          captureOutput(cache, outputDesc, sdrWhiteNits, reusedDuplication);
        if (attempt.failed() && reusedDuplication) {
            bool ready;
            if (attempt.hr == DXGI_ERROR_WAIT_TIMEOUT) {
                cache.duplication.Reset();
                ready = duplicateOutput(cache);
            } else {
                cache = CaptureCache{};
                ready =
                  prepareOutput(cache, monitor, monitorInfo, outputDesc) &&
                  isCapturableHdrOutput(outputDesc) &&
                  createDeviceAndDuplication(cache);
            }
            if (!ready) {
                cache = CaptureCache{};
                return;
            }
            attempt = captureOutput(cache, outputDesc, sdrWhiteNits, false);
        }
        if (attempt.failed()) {
            logFallback(attempt.failureReason, attempt.hr);
            cache = CaptureCache{};
            return;
        }
        // No conversion here: captureOutput already primed the LUT and the
        // staging texture, and the real capture path converts on the GUI
        // thread. Converting under g_captureMutex would only serialise grabs.
    }
}

void WindowsHdrCapture::invalidateHdrCache()
{
    // Called from the GUI-thread WM_DISPLAYCHANGE filter: never block
    // behind the background warm-up's captureOutput. The pending flag is
    // set unconditionally, so a missed lock still guarantees the next
    // verdict read (grabScreen/warmUpMonitor) clears the caches and
    // re-probes; pruneRemovedOutputs alone cannot recover a
    // still-connected monitor whose verdict went stale.
    g_hdrVerdictInvalidationPending.store(true);
    std::unique_lock<std::mutex> lock(g_captureMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        return;
    }
    if (g_hdrVerdictInvalidationPending.exchange(false)) {
        g_hdrWhiteNitsByMonitor.clear();
        g_captureCaches.clear();
    }
}
