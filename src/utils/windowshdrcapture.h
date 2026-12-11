// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Flameshot Contributors

#pragma once

#include <QPixmap>

#include <windows.h>

class QImage;
class QScreen;

/**
 * @brief Screen capture for monitors running in Windows HDR mode.
 *
 * When HDR ("Advanced Color") is enabled, Windows composes the desktop in
 * FP16 scRGB, where SDR content sits at the user's SDR white level and video
 * or HDR content can be brighter. QScreen::grabWindow() reads the screen
 * through GDI, which collapses the HDR desktop into an 8-bit image before
 * SlickShot receives it, so the scRGB values are never seen and there is no
 * control over how they are reduced to 8 bits.
 *
 * On those monitors the desktop is instead captured as FP16 scRGB through
 * DXGI Desktop Duplication (IDXGIOutput5::DuplicateOutput1 in
 * R16G16B16A16_FLOAT), and the conversion to SDR is done here: values are
 * normalized to the monitor's SDR white level, so SDR white becomes sRGB
 * white and SDR content looks as it does on screen, then clamped to the SDR
 * range (values brighter than SDR white are clipped) and encoded as regular
 * 8-bit sRGB.
 *
 * Monitors that are not in HDR mode never use this path, so SDR users keep
 * the existing GDI capture unchanged.
 */
namespace WindowsHdrCapture {

/**
 * @brief Captures the whole monitor of @p screen when it is in HDR mode.
 *
 * Returns an SDR pixmap with the monitor's native pixel size and the screen's
 * device pixel ratio, like QScreen::grabWindow() does for a full screen grab.
 * Returns a null pixmap when the monitor is not in HDR mode or when anything
 * fails, so the caller can fall back to QScreen::grabWindow().
 */
QPixmap grabScreen(QScreen* screen);

/**
 * @brief Warms the desktop duplication for the monitor behind @p screen
 * without converting to a pixmap on the caller's thread.
 *
 * Resolves the DXGI output for @p screen's HMONITOR via DisplayConfig, then
 * runs the acquisition (including the first-touch frame wait) off the GUI
 * thread and discards the frame, so the first real capture reuses a ready
 * duplication with a 0 ms frame wait instead of paying the wait on the
 * activation path. Safe to call from a worker thread; returns quickly when
 * the monitor is not in HDR mode.
 */
void warmUpScreen(QScreen* screen);

/**
 * @brief Warms the desktop duplication for a monitor handle.
 *
 * Same as warmUpScreen() but takes the POD HMONITOR, so the daemon can
 * snapshot handles on the GUI thread and warm them on a worker thread
 * without racing QScreen lifetimes (QPointer is not thread-safe).
 */
void warmUpMonitor(HMONITOR monitor);

/**
 * @brief Resolves @p screen's HMONITOR handle (POD, thread-safe to copy).
 */
HMONITOR monitorHandleFor(QScreen* screen);

/**
 * @brief Drops the cached HDR verdicts (see grabScreen caching).
 *
 * Call after display changes (e.g. on WM_DISPLAYCHANGE) so a monitor that
 * toggled HDR or Advanced Color is re-probed on the next capture.
 */
void invalidateHdrCache();

/**
 * @brief Converts an FP16 scRGB desktop buffer to 8-bit sRGB.
 *
 * Normalizes values so that @p sdrWhiteNits becomes sRGB white (255), clamps
 * out-of-gamut or brighter-than-SDR-white values to [0, 255], and encodes
 * using the IEC 61966-2-1 sRGB transfer function.
 */
QImage convertScRgbToSdr(const uchar* bits,
                         qsizetype bytesPerLine,
                         int width,
                         int height,
                         double sdrWhiteNits);

} // namespace WindowsHdrCapture
