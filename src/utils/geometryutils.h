// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QRect>

class QPixmap;

namespace GeometryUtils {

struct RegionMapping
{
    QRect localLogical;
    QRect localPixmap;
    QRect globalLogical;
    bool valid{ false };
};

QRect logicalToPixmap(const QRect& rect, qreal dpr);
QRect pixmapToLogical(const QRect& rect, qreal dpr);
QSize logicalSize(const QSize& physical, qreal dpr);
QRect logicalRectForPixmap(const QRect& rect, const QPixmap& pixmap);
qreal effectiveDesktopPixelRatio(const QPixmap& pixmap,
                                 const QRect& desktopLogical);
// Per-axis variant: a DPR-1.0-tagged composite (multi-monitor
// windowsScreenshot) can carry different X and Y scales on rotated /
// mixed-axis desktops, which a single qMax() ratio collapses. Callers
// that size or crop by axis use this; the uniform-ratio helper above
// stays for the uniform case.
QSizeF effectiveDesktopPixelRatioXY(const QPixmap& pixmap,
                                    const QRect& desktopLogical);
QRect logicalToPhysicalDesktop(const QRect& logicalRegion,
                               const QList<QRect>& logicalScreens,
                               const QList<QRect>& physicalScreens);
// One physical rect per monitor the region touches, in screen order. Unlike
// the bounding-box union above, fragments keep gaps between offset/stacked
// monitors out of the result.
QList<QRect> logicalToPhysicalDesktopParts(const QRect& logicalRegion,
                                           const QList<QRect>& logicalScreens,
                                           const QList<QRect>& physicalScreens);
// Composites the region's per-monitor fragments from @p desktop onto a canvas
// sized by the fragments' extents (local 0-based offsets, gaps left black).
// Returns a null pixmap when no fragment intersects a valid desktop rect.
QPixmap extractRegionFromDesktopPixmap(const QPixmap& desktop,
                                       const QList<QRect>& parts);
RegionMapping mapRegionToScreen(const QRect& requested,
                                const QRect& screenLogical,
                                const QPixmap& pixmap);

} // namespace GeometryUtils
