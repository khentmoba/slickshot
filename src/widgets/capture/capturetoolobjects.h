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
    // Content version of everything below layer @p layer: bumped whenever a
    // tool below @p layer changes content (append/insert/move/remove/clear/
    // assign -- structural changes -- or an explicit touchLayer() from
    // CaptureWidget after drawMove/move/onSizeChanged/onColorChanged of that
    // layer). Effect tools key their cache on this instead of the global
    // compose generation, so moving an unrelated above-layer tool no longer
    // forces an effect recompute, while any edit below the effect does.
    // A composeRange() that repaints layers below @p layer WITHOUT a content
    // change (undo restore, layer reorder) leaves the version untouched only
    // if CaptureWidget touches the affected layers -- see touchLayer().
    quint64 belowLayerVersion(int layer) const;
    // belowLayerVersion() of the layer currently being painted by
    // composeRange(), or the global composeGeneration() when called outside
    // a compose (standalone process() paints in tests/previews).
    static quint64 currentBelowVersion();
    // Marks layer @p index's content as changed: advances the versions of
    // every layer above it. Called by CaptureWidget when a tool's geometry,
    // thickness, or color changes outside CaptureToolObjects' control.
    void touchLayer(int index);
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
    // bumpGeneration: whether this compose starts from a fresh source
    // (true, the default) or repaints layers over an unchanged base
    // (false, the per-drag-frame range compose -- audit P1).
    void composeRange(QPixmap& pixmap,
                      int first,
                      int end,
                      const QRect& clipRect = QRect(),
                      bool bumpGeneration = true) const;
    // Monotonically increasing compose generation, bumped by a fresh-source
    // composeRange() (a full or clipped recompose over a newly seeded
    // source). Effect tools (pixelate/invert) key their cached effect on
    // it: cacheKey() of the target pixmap does NOT advance while a QPainter
    // is still active on it, so a below-effect tool repainted earlier in
    // the same compose is invisible to a cacheKey sampled mid-compose and
    // the effect could draw stale pixels for one compose (e.g. an
    // immediate copy/export after editing under a secure-pixelate region).
    //
    // A range compose that repaints layers over a drag base does NOT bump:
    // during a drag the layers below the effect never change (the base is
    // composed once per drag), so the effect pixels are identical and the
    // cached effect stays valid -- bumping per mouse-move forced a full
    // pixelate/invert recompute on every drag frame (audit P1).
    static quint64 composeGeneration();
    QPointer<CaptureTool> at(int index);
    CaptureToolObjects& operator=(const CaptureToolObjects& other);
    // Deep-copies the tools (like copy assignment); used when a snapshot
    // must be duplicated rather than adopted.
    CaptureToolObjects(const CaptureToolObjects& other);
    // Move assignment steals the other's list (and layer versions),
    // leaving the source empty so its later clear() is a no-op. The move
    // constructor is declared at the top of this class -- without it,
    // std::move(...) arguments would select the deep-copy constructor
    // above and the "adoption" would silently copy.

private:
    int findWithRadius(const QPoint& pos,
                       QSize captureSize,
                       int radius,
                       QSet<int>* tested);

    // class members
    QList<QPointer<CaptureTool>> m_captureToolObjects;
    // Audit: size carrier for hit-testing. drawSearchArea() forwards the
    // pixmap to process() for tools without an override, and process()
    // implementations may read devicePixelRatio()/rect() -- an empty
    // pixmap mis-hits those. Reused across find() calls (resized when the
    // search area grows) instead of allocating per candidate.
    QPixmap m_hitTestCarrier;
    int m_hitTestPatchCount = 0;
    // Per-layer content versions (D1 fix): entry i is bumped when layer i's
    // content changes (structural op, or touchLayer() from CaptureWidget);
    // composeRange() NEVER stamps it -- that was the inert-optimization bug.
    // belowLayerVersion(L) is the max over i < L. Reset alongside
    // m_captureToolObjects in every structural op so no stale occupant's
    // version can leak into a later partial compose.
    mutable QVector<quint64> m_layerVersions;
    mutable quint64 m_versionCounter = 0;
    // Paint cursor mirrored into the statics beside composeGenerationStorage
    // (see the .cpp): the statics are what effect tools reach during
    // process(), these members just document the pairing. Nested composes
    // save/restore both.
    mutable int m_paintingLayer = -1;
    mutable quint64 m_paintingBelowVersion = 0;
};
