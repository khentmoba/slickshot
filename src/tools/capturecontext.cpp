// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "capturecontext.h"

// TODO rename
QPixmap CaptureContext::selectedScreenshotArea() const
{
    if (selection.isNull()) {
        return screenshot;
    }
    // Fractional-DPR edge selections can extend a device pixel past the
    // pixmap (extendedRect rounds origin and size independently); Qt clips
    // the copy either way, so intersect first to keep the exported size
    // honest. An empty intersection means the selection is invalid:
    // return a null pixmap so callers surface the failure instead of
    // silently exporting the whole screen.
    const QRect clipped = selection.intersected(screenshot.rect());
    if (clipped.isEmpty()) {
        return QPixmap();
    }
    return screenshot.copy(clipped);
}
