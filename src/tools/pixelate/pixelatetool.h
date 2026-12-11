// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstracttwopointtool.h"

#include <QImage>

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
    QImage computeEffect(const QPixmap& pixmap,
                         const QRect& selection,
                         const QRect& selectionScaled,
                         qreal pixelRatio,
                         bool useInsecurePixelate) const;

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
};
