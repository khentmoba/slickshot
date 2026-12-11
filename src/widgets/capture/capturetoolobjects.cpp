// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2021 Yurii Puchkov & Contributors

#include "capturetoolobjects.h"

#define SEARCH_RADIUS_NEAR 3
#define SEARCH_RADIUS_FAR 5
#define SEARCH_RADIUS_TEXT_HANDICAP 5

CaptureToolObjects::CaptureToolObjects(QObject* parent)
  : QObject(parent)
{}

CaptureToolObjects::CaptureToolObjects(CaptureToolObjects&& other) noexcept
  : QObject(other.parent())
  , m_captureToolObjects(std::exchange(other.m_captureToolObjects, {}))
{}

CaptureToolObjects& CaptureToolObjects::operator=(
  CaptureToolObjects&& other) noexcept
{
    if (this != &other) {
        clear();
        m_captureToolObjects = std::exchange(other.m_captureToolObjects, {});
    }
    return *this;
}

CaptureToolObjects::~CaptureToolObjects()
{
    clear();
}

void CaptureToolObjects::append(const QPointer<CaptureTool>& captureTool)
{
    if (!captureTool.isNull()) {
        // Drop a null copy() result instead of storing a null entry:
        // at() returns nullptr for null entries and callers that
        // dereference it (removeToolObject, commit) would crash.
        if (auto* copied = captureTool->copy(captureTool->parent())) {
            m_captureToolObjects.append(copied);
        }
    }
}

void CaptureToolObjects::insert(int index,
                                const QPointer<CaptureTool>& captureTool)
{
    if (!captureTool.isNull() && index >= 0 &&
        index <= m_captureToolObjects.size()) {
        if (auto* copied = captureTool->copy(captureTool->parent())) {
            m_captureToolObjects.insert(index, copied);
        }
    }
}

QPointer<CaptureTool> CaptureToolObjects::at(int index)
{
    if (index >= 0 && index < m_captureToolObjects.size()) {
        return m_captureToolObjects[index];
    }
    return nullptr;
}

void CaptureToolObjects::clear()
{
    for (const auto& item : m_captureToolObjects) {
        if (!item.isNull()) {
            delete item.data();
        }
    }
    m_captureToolObjects.clear();
}

QList<QPointer<CaptureTool>> CaptureToolObjects::captureToolObjects() const
{
    return m_captureToolObjects;
}

int CaptureToolObjects::size() const
{
    return static_cast<int>(m_captureToolObjects.size());
}

bool CaptureToolObjects::move(int from, int to)
{
    if (from < 0 || from >= m_captureToolObjects.size() || to < 0 ||
        to >= m_captureToolObjects.size() || from == to) {
        return false;
    }
    m_captureToolObjects.move(from, to);
    return true;
}

void CaptureToolObjects::removeAt(int index)
{
    if (index >= 0 && index < m_captureToolObjects.size()) {
        const QPointer<CaptureTool> item = m_captureToolObjects.takeAt(index);
        if (!item.isNull()) {
            delete item.data();
        }
    }
}

int CaptureToolObjects::find(const QPoint& pos, QSize captureSize)
{
    if (m_captureToolObjects.empty()) {
        return -1;
    }
    // first attempt to find at exact position
    int index = findWithRadius(pos, captureSize, SEARCH_RADIUS_NEAR);
    if (-1 == index) {
        // second attempt to find at position with radius
        index = findWithRadius(pos, captureSize, SEARCH_RADIUS_FAR);
    }
    return index;
}

bool CaptureToolObjects::anyNear(const QPoint& pos) const
{
    for (const auto& toolItem : m_captureToolObjects) {
        if (toolItem.isNull()) {
            continue;
        }
        const QRect bounds = toolItem->boundingRect();
        if (!bounds.isValid()) {
            continue;
        }
        constexpr int radius = SEARCH_RADIUS_FAR;
        if (bounds.adjusted(-radius, -radius, radius, radius).contains(pos)) {
            return true;
        }
    }
    return false;
}

int CaptureToolObjects::findWithRadius(const QPoint& pos,
                                       QSize captureSize,
                                       int radius)
{
    const QRect canvas(QPoint(0, 0), captureSize);
    for (int index = size() - 1; index >= 0; --index) {
        const QPointer<CaptureTool> toolItem = m_captureToolObjects.at(index);
        if (toolItem.isNull()) {
            continue;
        }
        int currentRadius = radius;
        if (toolItem->type() == CaptureTool::TYPE_TEXT) {
            if (currentRadius > SEARCH_RADIUS_NEAR) {
                // Text already has a big currentRadius and no need to search
                // with a bit bigger currentRadius than
                // SEARCH_RADIUS_TEXT_HANDICAP + SEARCH_RADIUS_NEAR
                continue;
            }

            // Text has spaces inside to need to take a bigger currentRadius for
            // text objects search
            currentRadius += SEARCH_RADIUS_TEXT_HANDICAP;
        }

        const QRect bounds = toolItem->boundingRect();
        if (toolItem->type() == CaptureTool::TYPE_TEXT && bounds.isValid() &&
            bounds.contains(pos)) {
            return index;
        }
        if (bounds.isValid() &&
            !bounds
               .adjusted(
                 -currentRadius, -currentRadius, currentRadius, currentRadius)
               .contains(pos)) {
            continue;
        }

        // Only the square around the click matters. Clip it to the canvas so
        // no pixel outside the image is ever read.
        const int side = (2 * currentRadius) + 1;
        const QRect area =
          QRect(pos - QPoint(currentRadius, currentRadius), QSize(side, side))
            .intersected(canvas);
        if (area.isEmpty()) {
            continue;
        }

        // Draw only this object, and only inside its own area, so objects
        // above it cannot leak into the result.
        // Paint straight into a CPU QImage instead of a QPixmap: converting
        // the pixmap back with toImage() forces a GPU->CPU readback on every
        // hover move (updateCursor runs per mouse-move event).
        QImage image(area.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        if (!image.isNull()) {
            QPainter painter(&image);
            painter.translate(-area.topLeft());
            // The pixmap argument is a size carrier only (overrides ignore
            // it); pass an empty pixmap instead of allocating one per
            // candidate just for its size.
            toolItem->drawSearchArea(painter, QPixmap());
            painter.end();
        }
        for (int row = 0; row < image.height(); ++row) {
            const QRgb* scan =
              reinterpret_cast<const QRgb*>(image.constScanLine(row));
            for (int column = 0; column < image.width(); ++column) {
                if (scan[column] != 0) {
                    // object was found, return it index (layer index)
                    return index;
                }
            }
        }
    }
    // no object at current pos found
    return -1;
}

namespace {
quint64& composeGenerationStorage()
{
    static quint64 generation = 0;
    return generation;
}
} // namespace

quint64 CaptureToolObjects::composeGeneration()
{
    return composeGenerationStorage();
}

void CaptureToolObjects::composeRange(QPixmap& pixmap,
                                      int first,
                                      int end,
                                      const QRect& clipRect) const
{
    const int last = qMin(end, size());
    const int start = qMax(first, 0);
    if (start >= last) {
        return;
    }
    // New compose generation: effect tools key their cache on this so a
    // below-effect edit earlier in the same compose is never missed
    // (cacheKey does not advance while the sole painter is alive).
    ++composeGenerationStorage();
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    if (clipRect.isValid()) {
        painter.setClipRect(clipRect);
    }
    for (int index = start; index < last; ++index) {
        const QPointer<CaptureTool>& toolItem = m_captureToolObjects.at(index);
        if (toolItem.isNull()) {
            continue;
        }
        if (clipRect.isValid() &&
            !toolItem->boundingRect().intersects(clipRect)) {
            continue;
        }
        toolItem->process(painter, pixmap);
    }
}

CaptureToolObjects& CaptureToolObjects::operator=(
  const CaptureToolObjects& other)
{
    if (this == &other) {
        return *this;
    }

    QList<QPointer<CaptureTool>> newObjects;
    newObjects.reserve(other.m_captureToolObjects.size());
    for (const auto& item : other.m_captureToolObjects) {
        if (item.isNull()) {
            continue;
        }
        if (auto* copied = item->copy(item->parent())) {
            newObjects.append(copied);
        }
    }

    clear();
    m_captureToolObjects = std::move(newObjects);
    return *this;
}
