// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "inverttool.h"

#include "utils/geometryutils.h"
#include "widgets/capture/capturetoolobjects.h"

#include <QFutureWatcher>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QtConcurrentRun>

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
    // Async state is not carried over: the copy recomputes fresh, and the
    // source's in-flight completion must not install into the copy.
    tool->m_pendingCompute = false;
    tool->m_computeGeneration = 0;
    return tool;
}

void InvertTool::invalidateCache()
{
    m_effectValid = false;
    m_cachedEffect = QImage();
    m_hasEntrySourceKey = false;
    // Discard any in-flight background compute: its generation no longer
    // matches, so the completion is dropped instead of installing stale.
    m_pendingCompute = false;
    m_pendingWatcher = nullptr;
    m_pendingSample = QImage();
    ++m_computeGeneration;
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
        // Finding #6: a cache miss copied+inverted the whole selection on
        // the GUI thread inside composeRange (commit/undo freeezes at 4K).
        // Snapshot the region (cheap copy), compute the inversion on the
        // thread pool, and paint a placeholder until it lands. The
        // REQ_REPAINT_EFFECT completion recomposes so the real effect
        // appears without blocking.
        // Outside a live capture (tests/previews without a CaptureWidget
        // listening) the sync path below is used instead: there is no
        // repaint target to trigger the async install.
        const bool hasRepaintTarget =
          receivers(SIGNAL(requestAction(Request))) > 0;
        if (!hasRepaintTarget) {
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
        } else {
            if (m_pendingCompute && m_pendingKey == key) {
                // Already computing this exact key: placeholder only.
                if (!selection.isEmpty()) {
                    painter.fillRect(selection, QBrush(QColor(0, 0, 0, 64)));
                }
                return;
            }
            const QRect selectionScaled =
              QRect(qRound(selection.x() * pixelRatio),
                    qRound(selection.y() * pixelRatio),
                    qRound(selection.width() * pixelRatio),
                    qRound(selection.height() * pixelRatio))
                .intersected(pixmap.rect());
            if (selectionScaled.isEmpty()) {
                return;
            }
            scheduleCompute(pixmap, selection, key, pixelRatio);
            painter.fillRect(selection, QBrush(QColor(0, 0, 0, 64)));
            m_hasEntrySourceKey = false;
            return;
        }
    }

    painter.drawImage(selection, m_cachedEffect);
    // This paint mutated the shared pixmap (advancing its cacheKey), so the
    // next paint must re-sample the source identity rather than reuse the
    // stale entry sample.
    m_hasEntrySourceKey = false;
}

void InvertTool::scheduleCompute(const QPixmap& pixmap,
                                 const QRect& selection,
                                 const EffectKey& key,
                                 qreal pixelRatio)
{
    Q_UNUSED(selection)
    const QRect selectionScaled =
      QRect(qRound(key.selection.x() * pixelRatio),
            qRound(key.selection.y() * pixelRatio),
            qRound(key.selection.width() * pixelRatio),
            qRound(key.selection.height() * pixelRatio))
        .intersected(pixmap.rect());
    if (selectionScaled.isEmpty()) {
        return;
    }
    // Snapshot on the GUI thread (the only place QPixmap is touched). The
    // inversion then runs on the thread pool over the private image.
    QImage sample = pixmap.copy(selectionScaled).toImage();
    if (sample.isNull()) {
        return;
    }
    const quint64 generation = ++m_computeGeneration;
    const EffectKey pendingKey = key;
    m_pendingKey = pendingKey;
    m_pendingCompute = true;
    m_pendingSample = sample;

    QPointer<InvertTool> guard(this);
    auto future = QtConcurrent::run([sample]() mutable {
        sample.invertPixels();
        return sample;
    });
    // Completion is delivered on this (GUI) thread via the watcher. Guard
    // the tool with QPointer so a destroyed tool drops the result.
    // QueuedConnection: process() runs inside composeRange()'s painter.
    // A tiny effect could finish before setFuture() and, with a direct
    // connection, emit REQ_REPAINT_EFFECT synchronously -- re-entering
    // composition with a second painter on the same pixmap.
    auto* watcher = new QFutureWatcher<QImage>(this);
    m_pendingWatcher = watcher;
    connect(watcher,
            &QFutureWatcher<QImage>::finished,
            this,
            [this, watcher, generation, pendingKey, guard]() {
                watcher->deleteLater();
                if (guard == nullptr || !m_pendingCompute ||
                    m_computeGeneration != generation) {
                    return; // stale (moved/invalidated/destroyed)
                }
                m_pendingCompute = false;
                m_pendingWatcher = nullptr;
                m_pendingSample = QImage();
                m_cachedEffect = watcher->result();
                // Adopt the CURRENT generation key: the source pixels are
                // unchanged by this install (only the placeholder paint
                // happened in between), so the effect keys on the live
                // generation instead of the schedule-time one -- otherwise
                // a layer-0/unversioned effect re-misses forever because
                // the repaint recompose bumps the generation it keys on.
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

bool InvertTool::flushPending()
{
    if (!m_pendingCompute) {
        return false;
    }
    if (m_pendingWatcher != nullptr) {
        // Wait for the background compute (short: the sample is already
        // copied) and install directly; the watcher's finished handler
        // then sees the generation advanced and drops its duplicate.
        m_pendingWatcher->waitForFinished();
        const QImage result = m_pendingWatcher->result();
        m_pendingCompute = false;
        ++m_computeGeneration;
        m_pendingWatcher = nullptr;
        m_pendingSample = QImage();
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
    // No watcher (should not happen): invert the kept sample synchronously.
    if (!m_pendingSample.isNull()) {
        QImage img = m_pendingSample;
        img.invertPixels();
        m_pendingCompute = false;
        ++m_computeGeneration;
        m_pendingSample = QImage();
        m_cachedEffect = img;
        EffectKey installed = m_pendingKey;
        installed.composeGeneration = CaptureToolObjects::currentBelowVersion();
        m_effectKey = installed;
        m_effectValid = true;
        return true;
    }
    return false;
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
