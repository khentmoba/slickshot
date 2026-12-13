// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstracttwopointtool.h"

#include <QFutureWatcher>
#include <QImage>

class InvertTool : public AbstractTwoPointTool
{
    Q_OBJECT
public:
    explicit InvertTool(QObject* parent = nullptr);

    QIcon icon(const QColor& background, bool inEditor) const override;
    QString name() const override;
    QString description() const override;
    QRect boundingRect() const override;

    CaptureTool* copy(QObject* parent = nullptr) override;
    void process(QPainter& painter, const QPixmap& pixmap) override;
    bool flushPending() override;
    bool hasPendingCompute() const override { return m_pendingCompute; }
    void drawSearchArea(QPainter& painter, const QPixmap& pixmap) override;
    void paintMousePreview(QPainter& painter,
                           const CaptureContext& context) override;

protected:
    CaptureTool::Type type() const override;

public slots:
    void pressed(CaptureContext& context) override;
    void drawStart(const CaptureContext& context) override;
    void drawEnd(const QPoint& p) override;
    void drawMove(const QPoint& p) override;
    void drawMoveWithAdjustment(const QPoint& p) override;
    void move(const QPoint& pos) override;

private:
    // The key includes the source pixmap's cacheKey (identity of the
    // pixels the effect was computed from) AND the compose generation:
    // cacheKey does not advance while the composeRange painter is alive,
    // so a below-effect tool repainted earlier in the same compose would
    // be invisible to a mid-compose sample. The generation bumps on
    // every composeRange() call, guaranteeing a recompute on the next
    // compose. See process() for why the key is sampled at compose entry
    // rather than on every paint.
    struct EffectKey
    {
        QRect selection;
        qint64 pixmapKey = 0;
        qreal devicePixelRatio = 1.0;
        quint64 composeGeneration = 0;

        bool operator==(const EffectKey& other) const
        {
            return selection == other.selection &&
                   pixmapKey == other.pixmapKey &&
                   qFuzzyCompare(devicePixelRatio, other.devicePixelRatio) &&
                   composeGeneration == other.composeGeneration;
        }
    };

    void invalidateCache();
    // Off-thread recompute (finding #6): snapshot the sample, compute the
    // inversion on the thread pool, and install + repaint when it finishes.
    void scheduleCompute(const QPixmap& pixmap,
                         const QRect& selection,
                         const EffectKey& key,
                         qreal pixelRatio);

    EffectKey m_effectKey;
    QImage m_cachedEffect;
    bool m_effectValid = false;
    // True between drawStart and drawEnd: the live-drag preview.
    bool m_dragging = false;
    // Source cacheKey sampled at compose entry (see process()).
    qint64 m_entrySourceKey = 0;
    bool m_hasEntrySourceKey = false;
    // Compose generation the entry sample belongs to (see process()).
    quint64 m_entryComposeGeneration = 0;
    // Async recompute state (finding #6): the key currently being computed
    // in the background, and a generation counter so a stale completion
    // (after a move/invalidation) is discarded instead of installed.
    EffectKey m_pendingKey;
    bool m_pendingCompute = false;
    quint64 m_computeGeneration = 0;
    // The in-flight watcher, kept so flushPending() can wait for it.
    QFutureWatcher<QImage>* m_pendingWatcher = nullptr;
    // Sample snapshot kept for the synchronous flush fallback.
    QImage m_pendingSample;
};
