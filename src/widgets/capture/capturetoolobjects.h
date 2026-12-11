// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2021 Yurii Puchkov & Contributors

#pragma once

#include "tools/capturetool.h"

#include <QList>
#include <QPointer>
#include <QSet>
#include <QVector>

class CaptureToolObjects : public QObject
{
public:
    explicit CaptureToolObjects(QObject* parent = nullptr);
    // Steal the other list's tool pointers (they are uniquely owned by
    // the list). The moved-from list is left empty and safe to destroy;
    // used by ModificationCommand so undo snapshots do not deep-copy the
    // whole list repeatedly. QObject parentage follows setParent() of
    // the destination object.
    CaptureToolObjects(CaptureToolObjects&& other) noexcept;
    CaptureToolObjects& operator=(CaptureToolObjects&& other) noexcept;
    ~CaptureToolObjects() override;
    QList<QPointer<CaptureTool>> captureToolObjects() const;
    void append(const QPointer<CaptureTool>& captureTool);
    void insert(int index, const QPointer<CaptureTool>& captureTool);
    bool move(int from, int to);
    void removeAt(int index);
    void clear();
    int size() const;
    int find(const QPoint& pos, QSize captureSize);
    // Number of failed hit-tests that painted a candidate patch (tests).
    int hitTestPatchCount() const { return m_hitTestPatchCount; }
    // Version of everything below layer @p layer: the generation stamped by
    // the last composeRange() whose range included layers below @p layer
    // (see composeRange()). Effect tools key their cache on this instead of
    // the global generation, so moving an unrelated above-layer tool no
    // longer forces an effect recompute, while any edit below the effect
    // still advances it and forces one.
    quint64 belowLayerVersion(int layer) const;
    // belowLayerVersion() of the layer currently being painted by
    // composeRange(), or the global composeGeneration() when called outside
    // a compose (standalone process() paints in tests/previews).
    static quint64 currentBelowVersion();
    // Cheap hover test: is any object near pos? Unlike find() this never
    // paints a patch, so it is safe to run on every mouse-move event.
    bool anyNear(const QPoint& pos) const;
    // Draws objects with index in [first, end) onto pixmap, in layer order.
    // When clipRect is valid, only paints clipped to it (objects whose
    // boundingRect does not intersect it are skipped entirely -- every
    // tool paints only inside its boundingRect, the effect tools read
    // only their own region from the pixmap, and the pixelate fringe is
    // inside its bounds), so a dirty-rect recompose can restrict itself
    // to the affected area instead of recomposing every tool.
    void composeRange(QPixmap& pixmap,
                      int first,
                      int end,
                      const QRect& clipRect = QRect()) const;
    // Monotonically increasing compose generation, bumped by every
    // composeRange() call. Effect tools (pixelate/invert) key their
    // cached effect on it: cacheKey() of the target pixmap does NOT
    // advance while a QPainter is still active on it, so a below-effect
    // tool repainted earlier in the same compose is invisible to a
    // cacheKey sampled mid-compose and the effect could draw stale
    // pixels for one compose (e.g. an immediate copy/export after
    // editing under a secure-pixelate region). A fresh generation per
    // compose guarantees the next compose recomputes.
    static quint64 composeGeneration();
    QPointer<CaptureTool> at(int index);
    CaptureToolObjects& operator=(const CaptureToolObjects& other);

private:
    int findWithRadius(const QPoint& pos,
                       QSize captureSize,
                       int radius,
                       QSet<int>* tested);

    // class members
    QList<QPointer<CaptureTool>> m_captureToolObjects;
    int m_hitTestPatchCount = 0;
    // Per-layer compose generations, stamped by composeRange() (const, hence
    // mutable): entry i is the generation of the last compose whose range
    // included layer i. belowLayerVersion(L) is the max over i < L.
    mutable QVector<quint64> m_layerGenerations;
    // Paint cursor mirrored into the statics beside composeGenerationStorage
    // (see the .cpp): the statics are what effect tools reach during
    // process(), these members just document the pairing. Nested composes
    // save/restore both.
    mutable int m_paintingLayer = -1;
    mutable quint64 m_paintingBelowVersion = 0;
};
