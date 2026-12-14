// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "pixelatetool.h"
#include "utils/confighandler.h"
#include "utils/geometryutils.h"
#include "widgets/capture/capturetoolobjects.h"

#include <QApplication>
#include <QColor>
#include <QFutureWatcher>
#include <QGraphicsBlurEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QImage>
#include <QPainter>
#include <QtConcurrentRun>
#include <algorithm>
#include <array>
#include <random>
#include <utility>

namespace {
// Audit D3: one namespace-scope flag shared by ctor and copy().
thread_local bool s_skipConfigReads = false;

// Audit: the insecure size<=1 branch used to render a QGraphicsScene blur
// twice (radius 10, then 12) synchronously on the GUI thread at commit --
// two full-selection renders that froze the UI for hundreds of ms at 4K.
// This is the same job as a plain QImage box blur: two separable passes
// over a private image, safe on a worker thread. The radius matches the
// old effective blur (12) but is reached in one pair of passes instead of
// two scene renders. Edge pixels are clamped (replicate), matching the
// scene renderer's edge behaviour closely enough for a redaction blur.
void boxBlurImageInPlace(QImage& image, int radius)
{
    if (image.isNull() || radius < 1 || image.width() < 2 ||
        image.height() < 2) {
        return;
    }
    const int w = image.width();
    const int h = image.height();
    const int r = qMin(radius, qMax(w, h));
    QImage tmp(image.size(), image.format());
    if (tmp.isNull()) {
        return;
    }
    auto clampIndex = [](int v, int hi) { return qBound(0, v, hi); };
    // Horizontal pass: image -> tmp.
    for (int y = 0; y < h; ++y) {
        const QRgb* src = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        QRgb* dst = reinterpret_cast<QRgb*>(tmp.scanLine(y));
        for (int x = 0; x < w; ++x) {
            qint64 sr = 0, sg = 0, sb = 0, sa = 0;
            for (int k = -r; k <= r; ++k) {
                const QRgb p = src[clampIndex(x + k, w - 1)];
                sr += qRed(p);
                sg += qGreen(p);
                sb += qBlue(p);
                sa += qAlpha(p);
            }
            const qint64 n = 2 * r + 1;
            dst[x] = qRgba(static_cast<int>(sr / n),
                           static_cast<int>(sg / n),
                           static_cast<int>(sb / n),
                           static_cast<int>(sa / n));
        }
    }
    // Vertical pass: tmp -> image.
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            qint64 sr = 0, sg = 0, sb = 0, sa = 0;
            for (int k = -r; k <= r; ++k) {
                const QRgb p = reinterpret_cast<const QRgb*>(
                  tmp.constScanLine(clampIndex(y + k, h - 1)))[x];
                sr += qRed(p);
                sg += qGreen(p);
                sb += qBlue(p);
                sa += qAlpha(p);
            }
            const qint64 n = 2 * r + 1;
            QRgb* dst = reinterpret_cast<QRgb*>(image.scanLine(y));
            dst[x] = qRgba(static_cast<int>(sr / n),
                           static_cast<int>(sg / n),
                           static_cast<int>(sb / n),
                           static_cast<int>(sa / n));
        }
    }
}
} // namespace

PixelateTool::PixelateTool(QObject* parent)
  : AbstractTwoPointTool(parent)
{
    // Audit: copy() copies m_insecurePixelate from the source; skip the
    // config read on the snapshot path. Read through the singleton so the
    // ~24 tool buttons built per capture activation do not each construct
    // a temporary ConfigHandler/QSettings (GUI-thread only).
    if (!s_skipConfigReads) {
        m_insecurePixelate = ConfigHandler::getInstance()->insecurePixelate();
    }
}

QIcon PixelateTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "pixelate.svg");
}

QString PixelateTool::name() const
{
    return tr("Pixelate");
}

CaptureTool::Type PixelateTool::type() const
{
    return CaptureTool::TYPE_PIXELATE;
}

QString PixelateTool::description() const
{
    return tr("Set Pixelate as the paint tool.");
}

QRect PixelateTool::boundingRect() const
{
    if (!isValid()) {
        return {};
    }
    return QRect(points().first, points().second).normalized();
}

CaptureTool* PixelateTool::copy(QObject* parent)
{
    const bool prev = s_skipConfigReads;
    s_skipConfigReads = true;
    auto* tool = new PixelateTool(parent);
    s_skipConfigReads = prev;
    copyParams(this, tool);
    tool->m_insecurePixelate = m_insecurePixelate;
    tool->m_dragging = m_dragging;
    tool->m_effectKey = m_effectKey;
    tool->m_cachedEffect = m_cachedEffect;
    tool->m_effectValid = m_effectValid;
    // The entry sample is per-compose transient state; a copy starts a
    // fresh compose and must re-sample the source identity.
    tool->m_hasEntrySourceKey = false;
    tool->m_entryComposeGeneration = 0;
    tool->m_pendingCompute = false;
    tool->m_computeGeneration = 0;
    return tool;
}

void PixelateTool::invalidateCache()
{
    m_effectValid = false;
    m_cachedEffect = QImage();
    m_hasEntrySourceKey = false;
    m_pendingCompute = false;
    m_pendingWatcher = nullptr;
    m_pendingSource = QImage();
    m_pendingFringe = {};
    ++m_computeGeneration;
}

void PixelateTool::drawStart(const CaptureContext& context)
{
    AbstractTwoPointTool::drawStart(context);
    m_dragging = true;
    invalidateCache();
}

void PixelateTool::drawEnd(const QPoint& p)
{
    AbstractTwoPointTool::drawEnd(p);
    m_dragging = false;
    invalidateCache();
}

void PixelateTool::drawMove(const QPoint& p)
{
    AbstractTwoPointTool::drawMove(p);
    invalidateCache();
}

void PixelateTool::drawMoveWithAdjustment(const QPoint& p)
{
    AbstractTwoPointTool::drawMoveWithAdjustment(p);
    invalidateCache();
}

void PixelateTool::move(const QPoint& pos)
{
    AbstractTwoPointTool::move(pos);
    invalidateCache();
}

void PixelateTool::onSizeChanged(int size)
{
    AbstractTwoPointTool::onSizeChanged(size);
    invalidateCache();
}

/**
 * Since pixelation does not protect the contents of the pixelated area
 * (see e.g. https://github.com/bishopfox/unredacter),
 * _pseudo-pixelation_ is used:
 *
 * Only colors from the fringe of the selected area are used to generate
 * a pixelation-like effect. The interior of the selected area is not used
 * as an input at all and hence can not be recovered.
 *
 */
void PixelateTool::process(QPainter& painter, const QPixmap& pixmap)
{
    const bool useInsecurePixelate = m_insecurePixelate;
    // Audit F9 (extended): while the user is dragging, all three effect
    // paths recompute per mouse-move paint on the UI thread - the secure
    // noise loop especially. During a drag draw a cheap translucent fill
    // (like drawSearchArea) and run the full compute once on drawEnd.
    if (m_dragging) {
        const QRect bounds = boundingRect();
        if (!bounds.isEmpty()) {
            painter.fillRect(bounds, QBrush(QColor(0, 0, 0, 128)));
        }
        return;
    }

    const qreal pixelRatio = pixmap.devicePixelRatio();
    if (pixelRatio <= 0.0 || pixmap.isNull()) {
        return;
    }
    const QRect logicalBounds(
      QPoint(0, 0), GeometryUtils::logicalSize(pixmap.size(), pixelRatio));
    QRect selection = boundingRect().intersected(logicalBounds);
    if (selection.isEmpty()) {
        return;
    }
    const QRect selectionScaled =
      GeometryUtils::logicalToPixmap(selection, pixelRatio)
        .intersected(pixmap.rect());
    if (selectionScaled.isEmpty()) {
        return;
    }

    // The effect is deterministic for these inputs. Reuse the cached image
    // across paints (and mouse-move driven repaints) until one of them
    // changes. The pixmap cacheKey is the source identity (a below-effect
    // edit changes the composed pixmap and advances it, so the effect
    // recomputes), but composeRange paints tools into this very pixmap, so
    // the key is sampled at compose entry rather than on every paint (see
    // the end of process() for the re-sample). cacheKey does NOT advance
    // while that single painter is still alive, so a below-effect tool
    // repainted earlier in the same compose is invisible to the sample:
    // the compose generation (bumped by every composeRange) closes that
    // hole by forcing a recompute on the next compose.
    // Key on the BELOW-layer version (layers under this effect), not the
    // global generation: moving/editing a tool ABOVE this effect cannot
    // change the pixels it samples, so it must not force the per-pixel
    // noise recompute. Any edit at or below this layer stamps a fresh
    // generation into layers < this one and advances the key. Outside a
    // composeRange() this falls back to the global generation (conservative).
    const quint64 generation = CaptureToolObjects::currentBelowVersion();
    if (!m_hasEntrySourceKey || m_entryComposeGeneration != generation) {
        m_entrySourceKey = pixmap.cacheKey();
        m_entryComposeGeneration = generation;
        m_hasEntrySourceKey = true;
    }
    const EffectKey key{
        selection, size(), useInsecurePixelate, m_entrySourceKey, generation
    };
    if (!m_effectValid || !(m_effectKey == key)) {
        // Finding #6: a cache miss ran the full effect (fringe copies /
        // per-pixel noise loop) on the GUI thread inside composeRange.
        // Snapshot the inputs on the GUI thread, compute on the thread
        // pool, and paint the dragging placeholder until it lands. The
        // REQ_REPAINT_EFFECT completion recomposes so the real effect
        // appears without blocking. Without a CaptureWidget listener
        // (tests/previews) there is no repaint target, so fall back to
        // the synchronous compute.
        const bool hasRepaintTarget =
          receivers(SIGNAL(requestAction(Request))) > 0;
        // Audit: the insecure size<=1 blur is now a plain QImage box blur
        // (computeEffectImage), so it may run on the thread pool like every
        // other branch instead of forcing a synchronous GUI-thread commit.
        if (!hasRepaintTarget) {
            m_cachedEffect = computeEffect(pixmap,
                                           selection,
                                           selectionScaled,
                                           pixelRatio,
                                           useInsecurePixelate);
            m_effectKey = key;
            m_effectValid = true;
        } else {
            if (m_pendingCompute && m_pendingKey == key) {
                painter.fillRect(selection, QBrush(QColor(0, 0, 0, 128)));
                m_hasEntrySourceKey = false;
                return;
            }
            scheduleCompute(pixmap,
                            key,
                            selection,
                            selectionScaled,
                            pixelRatio,
                            useInsecurePixelate);
            painter.fillRect(selection, QBrush(QColor(0, 0, 0, 128)));
            m_hasEntrySourceKey = false;
            return;
        }
    }
    const bool prevSmooth =
      painter.testRenderHint(QPainter::SmoothPixmapTransform);
    if (!useInsecurePixelate || size() > 1) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }
    painter.drawImage(selection, m_cachedEffect);
    if (prevSmooth != painter.testRenderHint(QPainter::SmoothPixmapTransform)) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, prevSmooth);
    }
    // This paint mutated the shared pixmap (advancing its cacheKey), so the
    // next paint must re-sample the source identity rather than reuse the
    // stale entry sample.
    m_hasEntrySourceKey = false;
}

void PixelateTool::scheduleCompute(const QPixmap& pixmap,
                                   const EffectKey& key,
                                   const QRect& selection,
                                   const QRect& selectionScaled,
                                   qreal pixelRatio,
                                   bool useInsecurePixelate)
{
    // Snapshot the inputs on the GUI thread: the region copy (insecure) or
    // the fringe rows (secure). computeEffectImage is the thread-safe core
    // shared with the synchronous path (every branch, including the
    // insecure size<=1 box blur, operates only on QImage now).
    const QRect scaledSelection = selectionScaled;
    const QRect logicalSelection = selection;
    const int toolSize = size();
    QImage sourceCopy;
    if (useInsecurePixelate) {
        sourceCopy = pixmap.copy(selectionScaled).toImage();
        if (sourceCopy.isNull()) {
            return;
        }
    }
    // Secure path: extract the outside-only fringe on the GUI thread (the
    // only place QPixmap is touched). The noise loop runs in the worker
    // over these private images.
    std::array<QImage, 4> fringeImages;
    if (!useInsecurePixelate) {
        fringeImages = extractFringe(pixmap, selectionScaled);
    }
    const quint64 generation = ++m_computeGeneration;
    const EffectKey pendingKey = key;
    m_pendingKey = pendingKey;
    m_pendingCompute = true;
    m_pendingSource = sourceCopy;
    m_pendingFringe = fringeImages;
    m_pendingSelection = logicalSelection;
    m_pendingScaled = scaledSelection;
    m_pendingSize = toolSize;
    m_pendingPixelRatio = pixelRatio;
    m_pendingInsecure = useInsecurePixelate;

    QPointer<PixelateTool> guard(this);
    auto future = QtConcurrent::run([sourceCopy,
                                     fringeImages,
                                     scaledSelection,
                                     logicalSelection,
                                     toolSize,
                                     pixelRatio,
                                     useInsecurePixelate]() mutable {
        return computeEffectImage(sourceCopy,
                                  logicalSelection,
                                  scaledSelection,
                                  toolSize,
                                  pixelRatio,
                                  useInsecurePixelate,
                                  useInsecurePixelate ? nullptr
                                                      : &fringeImages);
    });
    auto* watcher = new QFutureWatcher<QImage>(this);
    m_pendingWatcher = watcher;
    // QueuedConnection: process() runs inside composeRange()'s painter.
    // A tiny effect could finish before setFuture() and, with a direct
    // connection, emit REQ_REPAINT_EFFECT synchronously -- re-entering
    // composition with a second painter on the same pixmap.
    connect(
      watcher,
      &QFutureWatcher<QImage>::finished,
      this,
      [this, watcher, generation, pendingKey, guard]() {
          watcher->deleteLater();
          if (guard == nullptr || !m_pendingCompute ||
              m_computeGeneration != generation) {
              return;
          }
          m_pendingCompute = false;
          m_pendingWatcher = nullptr;
          m_pendingSource = QImage();
          m_pendingFringe = {};
          m_cachedEffect = watcher->result();
          EffectKey installed = pendingKey;
          installed.composeGeneration =
            CaptureToolObjects::currentBelowVersion();
          m_effectKey = installed;
          m_effectValid = !m_cachedEffect.isNull();
          if (m_effectValid) {
              emit requestAction(REQ_REPAINT_EFFECT);
          }
      },
      Qt::QueuedConnection);
    watcher->setFuture(future);
}

bool PixelateTool::flushPending()
{
    if (!m_pendingCompute) {
        return false;
    }
    if (m_pendingWatcher != nullptr) {
        m_pendingWatcher->waitForFinished();
        const QImage result = m_pendingWatcher->result();
        m_pendingCompute = false;
        ++m_computeGeneration;
        m_pendingWatcher = nullptr;
        m_pendingSource = QImage();
        m_pendingFringe = {};
        if (!result.isNull()) {
            m_cachedEffect = result;
            EffectKey installed = m_pendingKey;
            installed.composeGeneration =
              CaptureToolObjects::currentBelowVersion();
            m_effectKey = installed;
            m_effectValid = true;
        }
        return true;
    }
    if (!m_pendingSource.isNull() || m_pendingInsecure) {
        const QImage img =
          computeEffectImage(m_pendingSource,
                             m_pendingSelection,
                             m_pendingScaled,
                             m_pendingSize,
                             m_pendingPixelRatio,
                             m_pendingInsecure,
                             m_pendingInsecure ? nullptr : &m_pendingFringe);
        m_pendingCompute = false;
        ++m_computeGeneration;
        m_pendingSource = QImage();
        m_pendingFringe = {};
        if (!img.isNull()) {
            m_cachedEffect = img;
            EffectKey installed = m_pendingKey;
            installed.composeGeneration =
              CaptureToolObjects::currentBelowVersion();
            m_effectKey = installed;
            m_effectValid = true;
            return true;
        }
    }
    return false;
}

std::array<QImage, 4> PixelateTool::extractFringe(
  const QPixmap& pixmap,
  const QRect& selectionScaled) const
{
    QPoint const offset_top(0, selectionScaled.topLeft().y() == 0 ? 0 : -1);
    QPoint const offset_bottom(
      0,
      selectionScaled.bottomLeft().y() == pixmap.rect().bottomLeft().y() ? 0
                                                                         : 1);
    QPoint const offset_left(selectionScaled.topLeft().x() == 0 ? 0 : -1, 0);
    QPoint const offset_right(
      selectionScaled.topRight().x() == pixmap.rect().topRight().x() ? 0 : 1,
      0);
    const bool hasTop = offset_top.y() != 0;
    const bool hasBottom = offset_bottom.y() != 0;
    const bool hasLeft = offset_left.x() != 0;
    const bool hasRight = offset_right.x() != 0;
    auto copyRect = [&pixmap](const QRect& r) {
        return pixmap.copy(r).toImage();
    };
    QImage topFringe =
      hasTop ? copyRect(QRect(selectionScaled.topLeft() + offset_top,
                              selectionScaled.topRight() + offset_top))
             : QImage();
    QImage bottomFringe =
      hasBottom ? copyRect(QRect(selectionScaled.bottomLeft() + offset_bottom,
                                 selectionScaled.bottomRight() + offset_bottom))
                : QImage();
    QImage leftFringe =
      hasLeft ? copyRect(QRect(selectionScaled.topLeft() + offset_left,
                               selectionScaled.bottomLeft() + offset_left))
              : QImage();
    QImage rightFringe =
      hasRight ? copyRect(QRect(selectionScaled.topRight() + offset_right,
                                selectionScaled.bottomRight() + offset_right))
               : QImage();
    if (topFringe.isNull() && !bottomFringe.isNull()) {
        topFringe = bottomFringe;
    }
    if (bottomFringe.isNull() && !topFringe.isNull()) {
        bottomFringe = topFringe;
    }
    if (leftFringe.isNull() && !rightFringe.isNull()) {
        leftFringe = rightFringe;
    }
    if (rightFringe.isNull() && !leftFringe.isNull()) {
        rightFringe = leftFringe;
    }
    if (topFringe.isNull() && !leftFringe.isNull()) {
        topFringe = leftFringe;
        bottomFringe = leftFringe;
    }
    if (leftFringe.isNull() && !topFringe.isNull()) {
        leftFringe = topFringe;
        rightFringe = topFringe;
    }
    return { topFringe, bottomFringe, leftFringe, rightFringe };
}

QImage PixelateTool::computeEffectImage(
  const QImage& sourceImage,
  const QRect& selection,
  const QRect& selectionScaled,
  int toolSize,
  qreal pixelRatio,
  bool useInsecurePixelate,
  const std::array<QImage, 4>* fringeImages)
{
    (void)selectionScaled;
    const int width = qMax(
      1, static_cast<int>(selection.width() * (0.5 / qMax(1, toolSize + 1))));
    const int height = qMax(
      1, static_cast<int>(selection.height() * (0.5 / qMax(1, toolSize + 1))));
    const QSize effectSize(width, height);
    if (useInsecurePixelate) {
        if (toolSize <= 1) {
            // Audit: QImage box blur instead of two synchronous
            // QGraphicsScene renders on the GUI thread (see
            // boxBlurImageInPlace). Worker-safe and one pair of passes.
            QImage effect =
              sourceImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            effect.setDevicePixelRatio(pixelRatio);
            boxBlurImageInPlace(effect, 12);
            return effect;
        }
        const bool fastDownscale =
          static_cast<qlonglong>(sourceImage.width()) *
            static_cast<qlonglong>(sourceImage.height()) >
          2LL * 1024 * 1024;
        QImage downscaled = sourceImage.scaled(
          effectSize,
          Qt::IgnoreAspectRatio,
          fastDownscale ? Qt::FastTransformation : Qt::SmoothTransformation);
        return downscaled.scaled(selection.width(), selection.height());
    }
    quint32 prngState = 42u;
    auto nextFloat01 = [&prngState]() -> float {
        prngState ^= prngState << 13;
        prngState ^= prngState >> 17;
        prngState ^= prngState << 5;
        return static_cast<float>(prngState >> 8) * (1.0f / 16777216.0f);
    };
    auto nextApproxNormal = [&nextFloat01](float stddev) -> float {
        return (nextFloat01() + nextFloat01() + nextFloat01() - 1.5f) *
               (2.0f * stddev);
    };
    const float samplingStdDev2 = static_cast<float>(5 * toolSize + 1);
    (void)samplingStdDev2;
    constexpr float colorNoiseStdDev = 0.1f;
    (void)colorNoiseStdDev;
    std::array<QImage, 4> fringe =
      fringeImages ? *fringeImages : std::array<QImage, 4>{};
    for (auto& img : fringe) {
        if (img.format() != QImage::Format_ARGB32) {
            img = img.convertToFormat(QImage::Format_ARGB32);
        }
    }
    QImage pixelated = QImage(effectSize, QImage::Format_RGB32);
    pixelated.fill(Qt::black);
    // Secure noise loop (shared by sync + async paths).
    {
        const float samplingStdDevX = static_cast<float>(5 * toolSize + 1);
        QRgb* const outBitsX = reinterpret_cast<QRgb*>(pixelated.bits());
        const qsizetype outStrideX =
          pixelated.bytesPerLine() / static_cast<qsizetype>(sizeof(QRgb));
        std::array<const uchar*, 4> fringeBitsX{};
        std::array<qsizetype, 4> fringeStrideX{};
        std::array<int, 4> fringeWX{};
        std::array<int, 4> fringeHX{};
        for (int i = 0; i < 4; ++i) {
            fringeBitsX[i] = fringe[i].constBits();
            fringeStrideX[i] = fringe[i].bytesPerLine();
            fringeWX[i] = fringe[i].width();
            fringeHX[i] = fringe[i].height();
            if (fringeBitsX[i] == nullptr || fringeWX[i] <= 0 ||
                fringeHX[i] <= 0) {
                return pixelated;
            }
        }
        constexpr float inv255X = 1.0f / 255.0f;
        const float invWX = 1.0f / static_cast<float>(width);
        const float invHX = 1.0f / static_cast<float>(height);
        std::array<std::array<float, 3>, 4> samplesX;
        for (int y = 0; y < height; ++y) {
            QRgb* const outRow = outBitsX + y * outStrideX;
            float const vertical = y * invHX;
            float const minY = static_cast<float>(qMin(y, height - y)) * invHX;
            for (int x = 0; x < width; ++x) {
                float const n = nextApproxNormal(colorNoiseStdDev);
                float const horizontal = x * invWX;
                float const minX =
                  static_cast<float>(qMin(x, width - x)) * invWX;
                for (int i = 0; i < 4; ++i) {
                    int const sx = std::clamp(
                      static_cast<int>(horizontal * fringeWX[i] +
                                       nextApproxNormal(samplingStdDevX)),
                      0,
                      fringeWX[i] - 1);
                    int const sy = std::clamp(
                      static_cast<int>(vertical * fringeHX[i] +
                                       nextApproxNormal(samplingStdDevX)),
                      0,
                      fringeHX[i] - 1);
                    QRgb const p = reinterpret_cast<const QRgb*>(
                      fringeBitsX[i] + sy * fringeStrideX[i])[sx];
                    samplesX[i][0] = static_cast<float>(qRed(p)) * inv255X;
                    samplesX[i][1] = static_cast<float>(qGreen(p)) * inv255X;
                    samplesX[i][2] = static_cast<float>(qBlue(p)) * inv255X;
                }
                float const weight_h = minX - minY + 0.5f;
                float const weight_v = 1.0f - weight_h;
                std::array<int, 3> rgb = { 0, 0, 0 };
                for (int i = 0; i < 3; ++i) {
                    float c = weight_h * ((1 - horizontal) * samplesX[2][i] +
                                          horizontal * samplesX[3][i]) +
                              weight_v * ((1 - vertical) * samplesX[0][i] +
                                          vertical * samplesX[1][i]) +
                              n;
                    rgb[i] = static_cast<int>(0xff * c);
                    rgb[i] = std::clamp(rgb[i], 0, 0xff);
                }
                outRow[x] = qRgb(rgb[0], rgb[1], rgb[2]);
            }
        }
        return pixelated;
    }
}

QImage PixelateTool::computeEffect(const QPixmap& pixmap,
                                   const QRect& selection,
                                   const QRect& selectionScaled,
                                   qreal pixelRatio,
                                   bool useInsecurePixelate) const
{
    const int toolSize = size();
    if (!useInsecurePixelate) {
        const auto fringe = extractFringe(pixmap, selectionScaled);
        return computeEffectImage(QImage(),
                                  selection,
                                  selectionScaled,
                                  toolSize,
                                  pixelRatio,
                                  false,
                                  &fringe);
    }
    const QImage sourceCopy = pixmap.copy(selectionScaled).toImage();
    return computeEffectImage(sourceCopy,
                              selection,
                              selectionScaled,
                              toolSize,
                              pixelRatio,
                              true,
                              nullptr);
}

void PixelateTool::drawSearchArea(QPainter& painter, const QPixmap& pixmap)
{
    Q_UNUSED(pixmap)
    painter.fillRect(boundingRect(), QBrush(Qt::black));
}

void PixelateTool::paintMousePreview(QPainter& painter,
                                     const CaptureContext& context)
{
    Q_UNUSED(context)
    Q_UNUSED(painter)
}

void PixelateTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}
