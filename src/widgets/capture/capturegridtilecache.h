// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 SlickShot contributors

#pragma once

#include <QImage>
#include <QPointF>
#include <QtGlobal>

class CaptureGridTileCache
{
public:
    struct Key
    {
        QPointF limit;
        qreal dpr = 1.0;
        qreal scale = 1.0;
        int gridSize = 0;
        QRgb color = 0;
        bool operator==(const Key&) const = default;
    };

    enum class Request
    {
        DrawDirect,
        BuildTile,
        UseCachedTile,
    };

    Request request(const Key& key)
    {
        if (!m_tile.isNull() && key == m_tileKey) {
            return Request::UseCachedTile;
        }
        m_tile = QImage();
        if (m_pending && key == m_pendingKey) {
            m_tileKey = key;
            m_pending = false;
            return Request::BuildTile;
        }
        m_pendingKey = key;
        m_pending = true;
        return Request::DrawDirect;
    }

    void setTile(const QImage& tile) { m_tile = tile; }

    // Audit: build-and-promote in one step (records the key so the next
    // request() with the same key returns UseCachedTile).
    void setTile(const Key& key, const QImage& tile)
    {
        m_tileKey = key;
        m_pending = false;
        m_tile = tile;
    }
    const QImage& tile() const { return m_tile; }

    void clear()
    {
        m_tile = QImage();
        m_pending = false;
    }

    static bool supportsDevicePixelRatio(qreal dpr, qreal scale)
    {
        return dpr > 0.0 && qFuzzyCompare(dpr, scale);
    }

    // Audit: grid sizes are physical pixels (drawGridDots steps by
    // gridSize/scale), so snapping and the grid origin must be computed in
    // physical space. This snaps a global logical coordinate to the nearest
    // physical grid multiple and returns it in logical pixels.
    static int snapCoordinateToPhysicalGrid(int logicalCoord,
                                            qreal scale,
                                            int gridSize)
    {
        if (scale <= 0.0 || gridSize <= 0) {
            return logicalCoord;
        }
        const qint64 physical =
          qRound64(static_cast<double>(logicalCoord) * scale);
        const qint64 snapped = qRound64(static_cast<double>(physical) /
                                        static_cast<double>(gridSize)) *
                               gridSize;
        return static_cast<int>(qRound(snapped / scale));
    }

    // Audit: floor-modulo of a physical coordinate by the (physical) grid
    // size, for aligning the grid origin to the global lattice. C++ % is
    // negative for negative coords, so this floors toward -infinity.
    static int floorPhysicalModulo(int physicalCoord, int gridSize)
    {
        if (gridSize <= 0) {
            return 0;
        }
        const int remainder = physicalCoord % gridSize;
        return remainder < 0 ? remainder + gridSize : remainder;
    }

    // Audit: decide whether a fresh tile must be built on this paint.
    // A dense lattice (tiny grid on a large selection) makes the first
    // direct per-dot paint the expensive one, so build immediately when
    // the estimated dot count is large.
    static bool shouldBuildTileNow(const Key& key, qint64 dotThreshold)
    {
        if (key.gridSize <= 0 || key.scale <= 0.0 || key.limit.x() <= 0.0 ||
            key.limit.y() <= 0.0) {
            return false;
        }
        const qint64 columns =
          static_cast<qint64>(key.limit.x() * key.scale / key.gridSize) + 1;
        const qint64 rows =
          static_cast<qint64>(key.limit.y() * key.scale / key.gridSize) + 1;
        return columns * rows >= dotThreshold;
    }

private:
    Key m_tileKey;
    QImage m_tile;
    Key m_pendingKey;
    bool m_pending{ false };
};
