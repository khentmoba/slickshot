// SPDX-License-Identifier: GPL-3.0-or-later

#include "geometryutils.h"

#include <QPainter>
#include <QPixmap>

#include <cmath>

namespace GeometryUtils {

QRect logicalToPixmap(const QRect& rect, qreal dpr)
{
    if (!rect.isValid() || dpr <= 0) {
        return {};
    }
    // Round origin and size independently (not floor+ceil): floor/ceil grows
    // fractional-DPR rects by up to a pixel per axis. Matches
    // logicalToPhysicalDesktop() and the macOS compositor.
    const QPoint topLeft(qRound(rect.left() * dpr), qRound(rect.top() * dpr));
    const QSize size(qRound(rect.width() * dpr), qRound(rect.height() * dpr));
    return QRect(topLeft, size);
}

QRect pixmapToLogical(const QRect& rect, qreal dpr)
{
    if (!rect.isValid() || dpr <= 0) {
        return {};
    }
    // Round origin and size independently, matching logicalToPixmap():
    // the previous floor/ceil pair inflated the result by up to a logical
    // pixel per axis at fractional DPR, so a round trip could grow a rect.
    const QPoint topLeft(qRound(rect.left() / dpr), qRound(rect.top() / dpr));
    const QSize size(qRound(rect.width() / dpr), qRound(rect.height() / dpr));
    return QRect(topLeft, size);
}

// Size counterpart of logicalToPixmap(): rounds each axis independently.
// QSizeF::toSize() truncates toward zero and would drop up to a logical
// pixel at fractional DPR (125%/150%/175%).
QSize logicalSize(const QSize& physical, qreal dpr)
{
    if (physical.isEmpty() || dpr <= 0) {
        return {};
    }
    return { qRound(physical.width() / dpr), qRound(physical.height() / dpr) };
}

QRect logicalRectForPixmap(const QRect& rect, const QPixmap& pixmap)
{
    return logicalToPixmap(rect, pixmap.devicePixelRatio());
}

qreal effectiveDesktopPixelRatio(const QPixmap& pixmap,
                                 const QRect& desktopLogical)
{
    if (pixmap.isNull() || desktopLogical.isEmpty()) {
        return 1.0;
    }
    if (pixmap.devicePixelRatio() > 1.0) {
        return pixmap.devicePixelRatio();
    }
    // Multi-monitor windowsScreenshot composites tag DPR 1.0 (the
    // single-monitor fast path tags the real screen DPR and is handled
    // above), so derive the ratio from the pixmap size relative to the
    // logical desktop.
    const qreal ratioX = qreal(pixmap.width()) / qreal(desktopLogical.width());
    const qreal ratioY =
      qreal(pixmap.height()) / qreal(desktopLogical.height());
    return qMax(1.0, qMax(ratioX, ratioY));
}

QList<QRect> logicalToPhysicalDesktopParts(const QRect& logicalRegion,
                                           const QList<QRect>& logicalScreens,
                                           const QList<QRect>& physicalScreens)
{
    QList<QRect> parts;
    if (logicalRegion.isEmpty() ||
        logicalScreens.size() != physicalScreens.size()) {
        return parts;
    }

    for (int i = 0; i < logicalScreens.size(); ++i) {
        const QRect& logical = logicalScreens.at(i);
        const QRect& physical = physicalScreens.at(i);
        if (logical.isEmpty() || physical.isEmpty()) {
            continue;
        }
        const QRect part = logicalRegion.intersected(logical);
        if (part.isEmpty()) {
            continue;
        }
        const qreal scaleX = qreal(physical.width()) / qreal(logical.width());
        const qreal scaleY = qreal(physical.height()) / qreal(logical.height());
        const QRect mapped(
          physical.x() + qRound((part.x() - logical.x()) * scaleX),
          physical.y() + qRound((part.y() - logical.y()) * scaleY),
          qRound(part.width() * scaleX),
          qRound(part.height() * scaleY));
        if (!mapped.isEmpty()) {
            parts.append(mapped);
        }
    }
    return parts;
}

QRect logicalToPhysicalDesktop(const QRect& logicalRegion,
                               const QList<QRect>& logicalScreens,
                               const QList<QRect>& physicalScreens)
{
    QRect result;
    for (const QRect& part : logicalToPhysicalDesktopParts(logicalRegion,
                                                           logicalScreens,
                                                           physicalScreens)) {
        result = result.isEmpty() ? part : result.united(part);
    }
    return result;
}

QPixmap extractRegionFromDesktopPixmap(const QPixmap& desktop,
                                       const QList<QRect>& parts)
{
    if (desktop.isNull()) {
        return {};
    }
    QRect bounds;
    for (const QRect& part : parts) {
        const QRect clipped = part.intersected(desktop.rect());
        if (clipped.isEmpty()) {
            continue;
        }
        bounds = bounds.isEmpty() ? clipped : bounds.united(clipped);
    }
    if (bounds.isEmpty()) {
        return {};
    }
    // Paint on an untagged pixmap and tag afterwards: QPainter works in
    // logical coordinates (device px / DPR), so tagging first would scale
    // every draw by the desktop DPR and garble the crop at scaled DPI.
    QPixmap result(bounds.size());
    result.fill(Qt::black);
    QPainter painter(&result);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    for (const QRect& part : parts) {
        const QRect clipped = part.intersected(desktop.rect());
        if (clipped.isEmpty()) {
            continue;
        }
        const QRect local(clipped.topLeft() - bounds.topLeft(),
                          clipped.size());
        painter.drawPixmap(local, desktop, clipped);
    }
    painter.end();
    result.setDevicePixelRatio(desktop.devicePixelRatio());
    return result;
}

RegionMapping mapRegionToScreen(const QRect& requested,
                                const QRect& screenLogical,
                                const QPixmap& pixmap)
{
    RegionMapping mapping;
    if (requested.isNull() || screenLogical.isEmpty() || pixmap.isNull()) {
        return mapping;
    }

    const QRect localLogical =
      requested.translated(-screenLogical.topLeft())
        .intersected(
          QRect(0, 0, screenLogical.width(), screenLogical.height()));
    if (localLogical.isEmpty()) {
        return mapping;
    }

    mapping.localLogical = localLogical;
    mapping.localPixmap = logicalRectForPixmap(localLogical, pixmap);
    mapping.globalLogical = localLogical.translated(screenLogical.topLeft());
    mapping.valid = mapping.localPixmap.isValid();
    return mapping;
}

} // namespace GeometryUtils
