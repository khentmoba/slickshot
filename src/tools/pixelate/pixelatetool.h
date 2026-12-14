// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstracttwopointtool.h"

#include <QFutureWatcher>
#include <QImage>
#include <array>

class PixelateTool : public AbstractTwoPointTool
{
    Q_OBJECT
public:
    explicit PixelateTool(QObject* parent = nullptr);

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

    // Test hook (public like CaptureWidget's *ForTest helpers): force the
    // insecure branch regardless of config so tests do not depend on the
    // ambient settings file.
    void setInsecurePixelateForTest(bool insecure)
    {
        m_insecurePixelate = insecure;
    }

protected:
    CaptureTool::Type type() const override;

public slots:
    void pressed(CaptureContext& context) override;
    void drawStart(const CaptureContext& context) override;
    void drawEnd(const QPoint& p) override;
    void drawMove(const QPoint& p) override;
    void drawMoveWithAdjustment(const QPoint& p) override;
    void move(const QPoint& pos) override;
    void onSizeChanged(int size) override;

private:
    // The effect is deterministic for a given selection, size, mode and
    // source pixmap, so it is computed once and reused across paints. The
    // key includes the source pixmap's cacheKey (identity of the pixels the
    // effect was computed from) AND the compose generation: cacheKey does
    // not advance while the composeRange painter is still alive, so a
    // below-effect tool repainted earlier in the same compose would be
    // invisible to a mid-compose cacheKey sample. The generation bumps on
    // every composeRange() call, guaranteeing a recompute on the next
    // compose. See process() for why the key is sampled at compose entry.
    struct EffectKey
    {
        QRect selection;
        int size = 0;
        bool insecure = false;
        qint64 pixmapKey = 0;
        quint64 composeGeneration = 0;
        bool operator==(const EffectKey& other) const
        {
            return selection == other.selection && size == other.size &&
                   insecure == other.insecure && pixmapKey == other.pixmapKey &&
                   composeGeneration == other.composeGeneration;
        }
    };

    void invalidateCache();
    // Off-thread recompute (finding #6): snapshots the fringe (secure mode)
    // or the region copy (insecure mode) on the GUI thread, computes on the
    // thread pool, installs + repaints when it finishes.
    void scheduleCompute(const QPixmap& pixmap,
                         const EffectKey& key,
                         const QRect& selection,
                         const QRect& selectionScaled,
                         qreal pixelRatio,
                         bool useInsecurePixelate);
    // Thread-safe effect core operating only on QImage inputs (already
    // snapshotted on the GUI thread). The synchronous computeEffect() and
    // the background scheduleCompute() share it.
    static QImage computeEffectImage(const QImage& sourceImage,
                                     const QRect& selection,
                                     const QRect& selectionScaled,
                                     int toolSize,
                                     qreal pixelRatio,
                                     bool useInsecurePixelate,
                                     const std::array<QImage, 4>* fringeImages);
    QImage computeEffect(const QPixmap& pixmap,
                         const QRect& selection,
                         const QRect& selectionScaled,
                         qreal pixelRatio,
                         bool useInsecurePixelate) const;
    // GUI-thread fringe extraction for the secure path; returns false when
    // no outside fringe exists (caller falls back to a black effect).
    std::array<QImage, 4> extractFringe(const QPixmap& pixmap,
                                        const QRect& selectionScaled) const;

    bool m_insecurePixelate = false;
    // True between drawStart and drawEnd: the live-drag preview.
    bool m_dragging = false;
    EffectKey m_effectKey;
    QImage m_cachedEffect;
    bool m_effectValid = false;
    // Source cacheKey sampled at compose entry (see process()).
    qint64 m_entrySourceKey = 0;
    bool m_hasEntrySourceKey = false;
    // Compose generation the entry sample belongs to (see process()).
    quint64 m_entryComposeGeneration = 0;
    // Async recompute state (finding #6): key being computed in the
    // background; a generation counter discards stale completions.
    EffectKey m_pendingKey;
    bool m_pendingCompute = false;
    quint64 m_computeGeneration = 0;
    // The in-flight watcher, kept so flushPending() can wait for it.
    QFutureWatcher<QImage>* m_pendingWatcher = nullptr;
    // Snapshots kept for the synchronous flush fallback.
    QImage m_pendingSource;
    std::array<QImage, 4> m_pendingFringe;
    QRect m_pendingSelection;
    QRect m_pendingScaled;
    int m_pendingSize = 0;
    qreal m_pendingPixelRatio = 1.0;
    bool m_pendingInsecure = false;
};
