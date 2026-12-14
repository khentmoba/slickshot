// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2021 Yurii Puchkov & Contributors

#include "capturetoolobjects.h"

#include <QPixmap>

#define SEARCH_RADIUS_NEAR 3
#define SEARCH_RADIUS_FAR 5
#define SEARCH_RADIUS_TEXT_HANDICAP 5

CaptureToolObjects::CaptureToolObjects(QObject* parent)
  : QObject(parent)
{}

CaptureToolObjects::CaptureToolObjects(CaptureToolObjects&& other) noexcept
  : QObject(other.parent())
  , m_captureToolObjects(std::exchange(other.m_captureToolObjects, {}))
  , m_layerVersions(std::exchange(other.m_layerVersions, {}))
  , m_versionCounter(other.m_versionCounter)
{}

CaptureToolObjects::CaptureToolObjects(const CaptureToolObjects& other)
  : QObject(other.parent())
  , m_versionCounter(other.m_versionCounter)
{
    // Deep-copy the tools (same contract as copy assignment): the deleted
    // QObject copy constructor cannot be used for the by-value undo
    // parameter, but a plain copy would alias tool instances.
    // Audit: mirror operator= exactly. The old copy skipped null entries
    // but copied m_layerVersions wholesale, so version i no longer
    // matched object i (belowLayerVersion() then fed stale versions to
    // the pixelate/invert effect caches), and it appended copy() results
    // without the null check append()/operator= perform. Fresh versions
    // per copied tool keep the two arrays aligned by construction.
    m_captureToolObjects.reserve(other.m_captureToolObjects.size());
    m_layerVersions.reserve(other.m_captureToolObjects.size());
    for (const auto& item : other.m_captureToolObjects) {
        if (item.isNull()) {
            continue;
        }
        if (auto* copied = item->copy(item->parent())) {
            m_captureToolObjects.append(copied);
            m_layerVersions.append(++m_versionCounter);
        }
    }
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
            m_layerVersions.append(++m_versionCounter);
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
            m_layerVersions.insert(index, ++m_versionCounter);
        }
    }
}

void CaptureToolObjects::touchLayer(int index)
{
    if (index >= 0 && index < m_captureToolObjects.size()) {
        if (index >= m_layerVersions.size()) {
            m_layerVersions.resize(m_captureToolObjects.size());
        }
        m_layerVersions[index] = ++m_versionCounter;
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
    // Reset versions with the layers (D1): no stale occupant's version may
    // leak into a later partial compose.
    m_layerVersions.clear();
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
    if (from < m_layerVersions.size() && to < m_layerVersions.size()) {
        m_layerVersions.move(from, to);
    }
    // A reorder changes what is below every layer between from and to.
    touchLayer(qMin(from, to));
    return true;
}

void CaptureToolObjects::removeAt(int index)
{
    if (index >= 0 && index < m_captureToolObjects.size()) {
        const QPointer<CaptureTool> item = m_captureToolObjects.takeAt(index);
        if (!item.isNull()) {
            delete item.data();
        }
        if (index < m_layerVersions.size()) {
            m_layerVersions.removeAt(index);
        }
        // Layers above the removed one now sit on different content below.
        touchLayer(index);
    }
}

int CaptureToolObjects::find(const QPoint& pos, QSize captureSize)
{
    if (m_captureToolObjects.empty()) {
        return -1;
    }
    m_hitTestPatchCount = 0;
    // Near hits win first. The far pass then tests ONLY the ring outside
    // the near square (pixels 4-5px from the click) for candidates the
    // near pass already painted -- skipping those candidates entirely (the
    // first L1 attempt) dropped ring hits and changed z-order wins (D4).
    // Candidates the near pass never reached are tested over the full far
    // square, exactly as before.
    QSet<int> nearTested;
    int index =
      findWithRadius(pos, captureSize, SEARCH_RADIUS_NEAR, &nearTested);
    if (-1 == index) {
        index =
          findWithRadius(pos, captureSize, SEARCH_RADIUS_FAR, &nearTested);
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
                                       int radius,
                                       QSet<int>* tested)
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
        // D4: on the far pass, a candidate already painted (and missed) at
        // the near radius must still be tested on the RING outside the near
        // square -- a stroke pixel 4-5px from the click lives there and the
        // old far pass found it. Painting the far square but scanning only
        // the ring preserves the old semantics without double-testing the
        // near square. Candidates not in `tested` scan the whole square.
        const bool alreadyNearTested = tested && tested->contains(index);
        const QRect nearSquare(
          pos - QPoint(SEARCH_RADIUS_NEAR, SEARCH_RADIUS_NEAR),
          QSize(2 * SEARCH_RADIUS_NEAR + 1, 2 * SEARCH_RADIUS_NEAR + 1));
        const bool ringOnly = alreadyNearTested &&
                              radius > SEARCH_RADIUS_NEAR &&
                              toolItem->type() != CaptureTool::TYPE_TEXT;
        if (tested) {
            tested->insert(index);
        }
        ++m_hitTestPatchCount;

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
            // Audit: the pixmap argument is a size carrier -- tools
            // without a drawSearchArea override forward it to process(),
            // which may read devicePixelRatio()/rect(). An empty pixmap
            // mis-hits those, so pass a correctly sized carrier (reused
            // across candidates, resized only when the search area grows).
            const int carrierWidth = area.width();
            const int carrierHeight = area.height();
            if (carrierWidth > 0 && carrierHeight > 0 &&
                (m_hitTestCarrier.width() < carrierWidth ||
                 m_hitTestCarrier.height() < carrierHeight)) {
                m_hitTestCarrier = QPixmap(carrierWidth, carrierHeight);
            }
            toolItem->drawSearchArea(painter, m_hitTestCarrier);
            painter.end();
        }
        for (int row = 0; row < image.height(); ++row) {
            const QRgb* scan =
              reinterpret_cast<const QRgb*>(image.constScanLine(row));
            for (int column = 0; column < image.width(); ++column) {
                if (ringOnly) {
                    // Skip pixels inside the near square: already tested.
                    const int gx = area.x() + column;
                    const int gy = area.y() + row;
                    if (nearSquare.contains(QPoint(gx, gy))) {
                        continue;
                    }
                }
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

// The below-layer version of the layer composeRange() is painting right now
// (0 outside a compose). Effect tools read it during process(); keeping the
// paint cursor in a function-local static lets them reach it without a back
// pointer to their CaptureToolObjects owner.
quint64& paintingBelowVersionStorage()
{
    static quint64 version = 0;
    return version;
}
int& paintingLayerStorage()
{
    static int layer = -1;
    return layer;
}
} // namespace

quint64 CaptureToolObjects::composeGeneration()
{
    return composeGenerationStorage();
}

void CaptureToolObjects::composeRange(QPixmap& pixmap,
                                      int first,
                                      int end,
                                      const QRect& clipRect,
                                      bool bumpGeneration) const
{
    const int last = qMin(end, size());
    const int start = qMax(first, 0);
    if (start >= last) {
        return;
    }
    // New compose generation: effect tools key their cache on this so a
    // below-effect edit earlier in the same compose is never missed
    // (cacheKey does not advance while the sole painter is alive).
    // Audit P1/D3: a range compose over an unchanged drag base passes
    // bumpGeneration=false -- its below-effect layers are identical to
    // the frame the effect was computed against, so the cached effect
    // stays valid instead of recomputing per mouse-move. The fresh-base
    // frame of a drag (or a pre-drag size/color edit) passes true.
    // Audit D1 (upstream): do NOT stamp per-layer versions here. The
    // version a paint reads is the content version accumulated before
    // this compose began; stamping the fresh generation into
    // [start, last) first made belowLayerVersion(effect) always read
    // that fresh value, so every compose recomputed every effect
    // (correct pixels, inert optimization). Versions advance only on
    // content change (append/insert/move/removeAt/clear/assign/
    // touchLayer), so an above-layer-only edit leaves the below-version
    // of an effect unchanged and its cache engages.
    if (bumpGeneration) {
        ++composeGenerationStorage();
    }
    const int savedPaintingLayer = paintingLayerStorage();
    const quint64 savedPaintingBelow = paintingBelowVersionStorage();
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
        m_paintingLayer = index;
        m_paintingBelowVersion = belowLayerVersion(index);
        paintingLayerStorage() = index;
        paintingBelowVersionStorage() = m_paintingBelowVersion;
        toolItem->process(painter, pixmap);
    }
    paintingLayerStorage() = savedPaintingLayer;
    paintingBelowVersionStorage() = savedPaintingBelow;
}

quint64 CaptureToolObjects::belowLayerVersion(int layer) const
{
    quint64 version = 0;
    const int upto = qMin(layer, m_layerVersions.size());
    for (int i = 0; i < upto; ++i) {
        version = qMax(version, m_layerVersions.at(i));
    }
    // A layer-0 effect (or a list with no recorded versions) falls back to
    // the global compose generation: conservative (always recomputes on the
    // next compose) and correct -- there is nothing below layer 0 to stay
    // stable against, and an unversioned list has unknown provenance.
    return version != 0 ? version : composeGenerationStorage();
}

quint64 CaptureToolObjects::currentBelowVersion()
{
    const quint64 version = paintingBelowVersionStorage();
    return version != 0 ? version : composeGenerationStorage();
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
    // Copies are new content: fresh versions for every layer (D1 reset).
    m_layerVersions.clear();
    m_layerVersions.resize(m_captureToolObjects.size());
    for (int i = 0; i < m_layerVersions.size(); ++i) {
        m_layerVersions[i] = ++m_versionCounter;
    }
    return *this;
}

CaptureToolObjects& CaptureToolObjects::operator=(
  CaptureToolObjects&& other) noexcept
{
    if (this != &other) {
        clear();
        m_captureToolObjects = std::exchange(other.m_captureToolObjects, {});
        m_layerVersions = std::exchange(other.m_layerVersions, {});
        m_versionCounter = other.m_versionCounter;
    }
    return *this;
}
