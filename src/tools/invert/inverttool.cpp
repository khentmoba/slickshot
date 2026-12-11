// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "inverttool.h"

#include "utils/geometryutils.h"
#include "widgets/capture/capturetoolobjects.h"

#include <QImage>
#include <QPainter>
#include <QPixmap>

InvertTool::InvertTool(QObject* parent)
  : AbstractTwoPointTool(parent)
{}

QIcon InvertTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "invert.svg");
}

QString InvertTool::name() const
{
    return tr("Invert");
}

CaptureTool::Type InvertTool::type() const
{
    return CaptureTool::TYPE_INVERT;
}

QString InvertTool::description() const
{
    return tr("Set Inverter as the paint tool");
}

QRect InvertTool::boundingRect() const
{
    if (!isValid()) {
        return {};
    }
    return QRect(points().first, points().second).normalized();
}

CaptureTool* InvertTool::copy(QObject* parent)
{
    auto* tool = new InvertTool(parent);
    copyParams(this, tool);
    // The entry sample is per-compose transient state; a copy starts a
    // fresh compose and must re-sample the source identity.
    tool->m_hasEntrySourceKey = false;
    tool->m_entryComposeGeneration = 0;
    return tool;
}

void InvertTool::invalidateCache()
{
    m_effectValid = false;
    m_cachedEffect = QImage();
    m_hasEntrySourceKey = false;
}

void InvertTool::drawStart(const CaptureContext& context)
{
    AbstractTwoPointTool::drawStart(context);
    m_dragging = true;
    invalidateCache();
}

void InvertTool::drawEnd(const QPoint& p)
{
    AbstractTwoPointTool::drawEnd(p);
    m_dragging = false;
    invalidateCache();
}

void InvertTool::drawMove(const QPoint& p)
{
    AbstractTwoPointTool::drawMove(p);
    invalidateCache();
}

void InvertTool::drawMoveWithAdjustment(const QPoint& p)
{
    AbstractTwoPointTool::drawMoveWithAdjustment(p);
    invalidateCache();
}

void InvertTool::move(const QPoint& pos)
{
    AbstractTwoPointTool::move(pos);
    invalidateCache();
}

void InvertTool::process(QPainter& painter, const QPixmap& pixmap)
{
    // Audit: during a drag the full-region invert recomputed on every
    // mouse-move paint. Draw a cheap translucent placeholder while
    // dragging; the real invert runs once on drawEnd/commit.
    if (m_dragging) {
        const QRect bounds = boundingRect();
        if (!bounds.isEmpty()) {
            painter.fillRect(bounds, QBrush(QColor(0, 0, 0, 64)));
        }
        return;
    }
    Q_UNUSED(pixmap)
    const qreal pixelRatio =
      pixmap.devicePixelRatio() > 0 ? pixmap.devicePixelRatio() : 1.0;
    const QRect logicalBounds(
      QPoint(0, 0), GeometryUtils::logicalSize(pixmap.size(), pixelRatio));
    const QRect selection = boundingRect().intersected(logicalBounds);
    if (selection.isEmpty()) {
        return;
    }

    // Source identity for the cache key. composeRange paints tools into
    // this very pixmap, so its cacheKey advances on every paint of every
    // tool — including this tool's own draw below — and keying on the live
    // value would miss on every paint. Sample it at compose entry instead:
    // the first paint of a compose sees the pristine source (the screenshot
    // plus any below-effect tools already composited), and paints of the
    // same compose reuse that sample. A below-effect edit changes the
    // composed pixmap, so the next compose samples a new key and the stale
    // effect recomputes. invalidateCache() (own move/resize) still drops
    // entries when this tool itself changes.
    //
    // cacheKey does NOT advance while the composeRange painter is alive,
    // so a below-effect tool repainted earlier in the same compose is
    // invisible to the entry sample. The compose generation (bumped by
    // every composeRange) closes that hole by forcing a recompute on the
    // next compose.
    // Key on the BELOW-layer version (see PixelateTool::process): edits above
    // this invert cannot change its sampled pixels and must not force the
    // copy+invert readback; edits at or below it advance the key.
    const quint64 generation = CaptureToolObjects::currentBelowVersion();
    if (!m_hasEntrySourceKey || m_entryComposeGeneration != generation) {
        m_entrySourceKey = pixmap.cacheKey();
        m_entryComposeGeneration = generation;
        m_hasEntrySourceKey = true;
    }
    const EffectKey key{ selection, m_entrySourceKey, pixelRatio, generation };
    if (!m_effectValid || !(m_effectKey == key)) {
        const QRect selectionScaled =
          QRect(qRound(selection.x() * pixelRatio),
                qRound(selection.y() * pixelRatio),
                qRound(selection.width() * pixelRatio),
                qRound(selection.height() * pixelRatio))
            .intersected(pixmap.rect());
        if (selectionScaled.isEmpty()) {
            return;
        }
        QImage img = pixmap.copy(selectionScaled).toImage();
        img.invertPixels();
        m_cachedEffect = img;
        m_effectKey = key;
        m_effectValid = true;
    }

    painter.drawImage(selection, m_cachedEffect);
    // This paint mutated the shared pixmap (advancing its cacheKey), so the
    // next paint must re-sample the source identity rather than reuse the
    // stale entry sample.
    m_hasEntrySourceKey = false;
}

void InvertTool::drawSearchArea(QPainter& painter, const QPixmap& pixmap)
{
    Q_UNUSED(pixmap)
    painter.fillRect(boundingRect(), QBrush(Qt::black));
}

void InvertTool::paintMousePreview(QPainter& painter,
                                   const CaptureContext& context)
{
    Q_UNUSED(context)
    Q_UNUSED(painter)
}

void InvertTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}
