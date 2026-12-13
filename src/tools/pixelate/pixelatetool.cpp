// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "pixelatetool.h"
#include "utils/confighandler.h"
#include "utils/geometryutils.h"
#include "widgets/capture/capturetoolobjects.h"

#include <QApplication>
#include <QColor>
#include <QGraphicsBlurEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QImage>
#include <QPainter>
#include <algorithm>
#include <array>
#include <random>

namespace {
// Audit D3: one namespace-scope flag shared by ctor and copy().
thread_local bool s_skipConfigReads = false;
} // namespace

PixelateTool::PixelateTool(QObject* parent)
  : AbstractTwoPointTool(parent)
{
    // Audit: copy() copies m_insecurePixelate from the source; skip the
    // config read on the snapshot path.
    if (!s_skipConfigReads) {
        m_insecurePixelate = ConfigHandler().insecurePixelate();
    }
}

QIcon PixelateTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "pixelate.svg");
}

QString PixelateTool::name() const
{
    return tr("Pixelate");
}

CaptureTool::Type PixelateTool::type() const
{
    return CaptureTool::TYPE_PIXELATE;
}

QString PixelateTool::description() const
{
    return tr("Set Pixelate as the paint tool.");
}

QRect PixelateTool::boundingRect() const
{
    if (!isValid()) {
        return {};
    }
    return QRect(points().first, points().second).normalized();
}

CaptureTool* PixelateTool::copy(QObject* parent)
{
    const bool prev = s_skipConfigReads;
    s_skipConfigReads = true;
    auto* tool = new PixelateTool(parent);
    s_skipConfigReads = prev;
    copyParams(this, tool);
    tool->m_insecurePixelate = m_insecurePixelate;
    tool->m_dragging = m_dragging;
    tool->m_effectKey = m_effectKey;
    tool->m_cachedEffect = m_cachedEffect;
    tool->m_effectValid = m_effectValid;
    // The entry sample is per-compose transient state; a copy starts a
    // fresh compose and must re-sample the source identity.
    tool->m_hasEntrySourceKey = false;
    tool->m_entryComposeGeneration = 0;
    return tool;
}

void PixelateTool::invalidateCache()
{
    m_effectValid = false;
    m_cachedEffect = QImage();
    m_hasEntrySourceKey = false;
}

void PixelateTool::drawStart(const CaptureContext& context)
{
    AbstractTwoPointTool::drawStart(context);
    m_dragging = true;
    invalidateCache();
}

void PixelateTool::drawEnd(const QPoint& p)
{
    AbstractTwoPointTool::drawEnd(p);
    m_dragging = false;
    invalidateCache();
}

void PixelateTool::drawMove(const QPoint& p)
{
    AbstractTwoPointTool::drawMove(p);
    invalidateCache();
}

void PixelateTool::drawMoveWithAdjustment(const QPoint& p)
{
    AbstractTwoPointTool::drawMoveWithAdjustment(p);
    invalidateCache();
}

void PixelateTool::move(const QPoint& pos)
{
    AbstractTwoPointTool::move(pos);
    invalidateCache();
}

void PixelateTool::onSizeChanged(int size)
{
    AbstractTwoPointTool::onSizeChanged(size);
    invalidateCache();
}

/**
 * Since pixelation does not protect the contents of the pixelated area
 * (see e.g. https://github.com/bishopfox/unredacter),
 * _pseudo-pixelation_ is used:
 *
 * Only colors from the fringe of the selected area are used to generate
 * a pixelation-like effect. The interior of the selected area is not used
 * as an input at all and hence can not be recovered.
 *
 */
void PixelateTool::process(QPainter& painter, const QPixmap& pixmap)
{
    const bool useInsecurePixelate = m_insecurePixelate;
    // Audit F9 (extended): while the user is dragging, all three effect
    // paths recompute per mouse-move paint on the UI thread - the secure
    // noise loop especially. During a drag draw a cheap translucent fill
    // (like drawSearchArea) and run the full compute once on drawEnd.
    if (m_dragging) {
        const QRect bounds = boundingRect();
        if (!bounds.isEmpty()) {
            painter.fillRect(bounds, QBrush(QColor(0, 0, 0, 128)));
        }
        return;
    }

    const qreal pixelRatio = pixmap.devicePixelRatio();
    if (pixelRatio <= 0.0 || pixmap.isNull()) {
        return;
    }
    const QRect logicalBounds(
      QPoint(0, 0), GeometryUtils::logicalSize(pixmap.size(), pixelRatio));
    QRect selection = boundingRect().intersected(logicalBounds);
    if (selection.isEmpty()) {
        return;
    }
    const QRect selectionScaled =
      GeometryUtils::logicalToPixmap(selection, pixelRatio)
        .intersected(pixmap.rect());
    if (selectionScaled.isEmpty()) {
        return;
    }

    // The effect is deterministic for these inputs. Reuse the cached image
    // across paints (and mouse-move driven repaints) until one of them
    // changes. The pixmap cacheKey is the source identity (a below-effect
    // edit changes the composed pixmap and advances it, so the effect
    // recomputes), but composeRange paints tools into this very pixmap, so
    // the key is sampled at compose entry rather than on every paint (see
    // the end of process() for the re-sample). cacheKey does NOT advance
    // while that single painter is still alive, so a below-effect tool
    // repainted earlier in the same compose is invisible to the sample:
    // the compose generation (bumped by every composeRange) closes that
    // hole by forcing a recompute on the next compose.
    // Key on the BELOW-layer version (layers under this effect), not the
    // global generation: moving/editing a tool ABOVE this effect cannot
    // change the pixels it samples, so it must not force the per-pixel
    // noise recompute. Any edit at or below this layer stamps a fresh
    // generation into layers < this one and advances the key. Outside a
    // composeRange() this falls back to the global generation (conservative).
    const quint64 generation = CaptureToolObjects::currentBelowVersion();
    if (!m_hasEntrySourceKey || m_entryComposeGeneration != generation) {
        m_entrySourceKey = pixmap.cacheKey();
        m_entryComposeGeneration = generation;
        m_hasEntrySourceKey = true;
    }
    const EffectKey key{
        selection, size(), useInsecurePixelate, m_entrySourceKey, generation
    };
    if (!m_effectValid || !(m_effectKey == key)) {
        m_cachedEffect = computeEffect(
          pixmap, selection, selectionScaled, pixelRatio, useInsecurePixelate);
        m_effectKey = key;
        m_effectValid = true;
    }
    const bool prevSmooth =
      painter.testRenderHint(QPainter::SmoothPixmapTransform);
    if (!useInsecurePixelate || size() > 1) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }
    painter.drawImage(selection, m_cachedEffect);
    if (prevSmooth != painter.testRenderHint(QPainter::SmoothPixmapTransform)) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, prevSmooth);
    }
    // This paint mutated the shared pixmap (advancing its cacheKey), so the
    // next paint must re-sample the source identity rather than reuse the
    // stale entry sample.
    m_hasEntrySourceKey = false;
}

QImage PixelateTool::computeEffect(const QPixmap& pixmap,
                                   const QRect& selection,
                                   const QRect& selectionScaled,
                                   qreal pixelRatio,
                                   bool useInsecurePixelate) const
{
    const int width = qMax(
      1, static_cast<int>(selection.width() * (0.5 / qMax(1, size() + 1))));
    const int height = qMax(
      1, static_cast<int>(selection.height() * (0.5 / qMax(1, size() + 1))));
    const QSize effectSize(width, height);

    if (useInsecurePixelate) {
        if (size() <= 1) {
            // Round, don't truncate: selectionScaled (from
            // logicalToPixmap) already rounds, and an off-by-one here
            // would shrink the blur image by a device pixel.
            const QSize physicalSize(selectionScaled.size());
            QImage effect(physicalSize, QImage::Format_ARGB32_Premultiplied);
            effect.setDevicePixelRatio(pixelRatio);
            effect.fill(Qt::transparent);

            QPainter effectPainter(&effect);
            auto* blur = new QGraphicsBlurEffect;
            blur->setBlurRadius(10);
            auto* item = new QGraphicsPixmapItem(pixmap.copy(selectionScaled));
            item->setGraphicsEffect(blur);

            QGraphicsScene scene;
            scene.addItem(item);

            const QRectF target(QPointF(0, 0), selection.size());
            scene.render(&effectPainter, target, QRectF());
            blur->setBlurRadius(12);
            // multiple repeat for make blur effect stronger
            scene.render(&effectPainter, target, QRectF());
            return effect;
        } else {
            // FastTransformation for large selections: the downscale
            // target is already tiny, so smooth resampling of millions
            // of source pixels only buys time, not quality (P4).
            // Threshold: >2 MP device pixels.
            const bool fastDownscale =
              static_cast<qlonglong>(selectionScaled.width()) *
                static_cast<qlonglong>(selectionScaled.height()) >
              2LL * 1024 * 1024;
            auto pixmapPixelated = pixmap.copy(selectionScaled);
            pixmapPixelated =
              pixmapPixelated.scaled(effectSize,
                                     Qt::IgnoreAspectRatio,
                                     fastDownscale ? Qt::FastTransformation
                                                   : Qt::SmoothTransformation);
            pixmapPixelated =
              pixmapPixelated.scaled(selection.width(), selection.height());
            return pixmapPixelated.toImage();
        }
    }

    // the PRNG is only used for visual effects and NOT part of the security
    // boundary. Fast xorshift32 + 3-uniform Irwin-Hall approximates Gaussian
    // noise without per-pixel log/sqrt on the UI thread.
    quint32 prngState = 42u;
    auto nextFloat01 = [&prngState]() -> float {
        prngState ^= prngState << 13;
        prngState ^= prngState >> 17;
        prngState ^= prngState << 5;
        return static_cast<float>(prngState >> 8) * (1.0f / 16777216.0f);
    };
    auto nextApproxNormal = [&nextFloat01](float stddev) -> float {
        // Sum of 3 U(0,1) minus 1.5 has mean 0 and variance 0.25 (stddev 0.5).
        return (nextFloat01() + nextFloat01() + nextFloat01() - 1.5f) *
               (2.0f * stddev);
    };

    const float samplingStdDev = static_cast<float>(5 * size() + 1);
    constexpr float colorNoiseStdDev = 0.1f;

    QPoint const offset_top(0, selectionScaled.topLeft().y() == 0 ? 0 : -1);
    QPoint const offset_bottom(
      0,
      selectionScaled.bottomLeft().y() == pixmap.rect().bottomLeft().y() ? 0
                                                                         : 1);
    QPoint const offset_left(selectionScaled.topLeft().x() == 0 ? 0 : -1, 0);
    QPoint const offset_right(
      selectionScaled.topRight().x() == pixmap.rect().topRight().x() ? 0 : 1,
      0);

    // Only values from the fringe will be used to compute the
    // pseudo-pixelation. A fringe that would fall ON the selection edge
    // (offset 0 because the selection touches a pixmap border) has no
    // outside pixels to sample: substituting the selection's own edge
    // row/column (or insetting 1px inside) would leak interior pixels
    // into the effect, breaking the guarantee above. So a border fringe
    // is replaced by its opposite fringe; the weighted sum below keeps
    // its weights (the opposite fringe is also an outside sample, so the
    // effect stays plausible). When both opposite sides touch borders
    // (selection spans the full pixmap dimension), the fringe is dropped
    // and its slot reuses the perpendicular outside fringe when one
    // exists, else the caller falls back to a black effect.
    const bool hasTop = offset_top.y() != 0;
    const bool hasBottom = offset_bottom.y() != 0;
    const bool hasLeft = offset_left.x() != 0;
    const bool hasRight = offset_right.x() != 0;
    auto copyRect = [&pixmap](const QRect& r) {
        return pixmap.copy(r).toImage();
    };
    QImage topFringe =
      hasTop ? copyRect(QRect(selectionScaled.topLeft() + offset_top,
                              selectionScaled.topRight() + offset_top))
             : QImage();
    QImage bottomFringe =
      hasBottom ? copyRect(QRect(selectionScaled.bottomLeft() + offset_bottom,
                                 selectionScaled.bottomRight() + offset_bottom))
                : QImage();
    QImage leftFringe =
      hasLeft ? copyRect(QRect(selectionScaled.topLeft() + offset_left,
                               selectionScaled.bottomLeft() + offset_left))
              : QImage();
    QImage rightFringe =
      hasRight ? copyRect(QRect(selectionScaled.topRight() + offset_right,
                                selectionScaled.bottomRight() + offset_right))
               : QImage();
    if (topFringe.isNull() && !bottomFringe.isNull()) {
        topFringe = bottomFringe;
    }
    if (bottomFringe.isNull() && !topFringe.isNull()) {
        bottomFringe = topFringe;
    }
    if (leftFringe.isNull() && !rightFringe.isNull()) {
        leftFringe = rightFringe;
    }
    if (rightFringe.isNull() && !leftFringe.isNull()) {
        rightFringe = leftFringe;
    }
    // Both sides of an axis touch borders: fill from the perpendicular
    // outside fringe if one exists (still outside-only samples).
    if (topFringe.isNull() && !leftFringe.isNull()) {
        topFringe = leftFringe;
        bottomFringe = leftFringe;
    }
    if (leftFringe.isNull() && !topFringe.isNull()) {
        leftFringe = topFringe;
        rightFringe = topFringe;
    }
    std::array<QImage, 4> fringe = {
        topFringe, bottomFringe, leftFringe, rightFringe
    };

    // Scanline access needs a known 32-bit layout. The screenshot is opaque,
    // so this reads the same color components as QImage::pixel()+QColor did.
    for (auto& img : fringe) {
        if (img.format() != QImage::Format_ARGB32) {
            img = img.convertToFormat(QImage::Format_ARGB32);
        }
    }

    // Image where the pseudo-pixelation is calculated.
    // This will later be scaled to cover the selected area.
    QImage pixelated = QImage(effectSize, QImage::Format_RGB32);
    pixelated.fill(Qt::black);
    QRgb* const outBits = reinterpret_cast<QRgb*>(pixelated.bits());
    const qsizetype outStride =
      pixelated.bytesPerLine() / static_cast<qsizetype>(sizeof(QRgb));

    std::array<const uchar*, 4> fringeBits{};
    std::array<qsizetype, 4> fringeStride{};
    std::array<int, 4> fringeW{};
    std::array<int, 4> fringeH{};
    for (int i = 0; i < 4; ++i) {
        fringeBits[i] = fringe[i].constBits();
        fringeStride[i] = fringe[i].bytesPerLine();
        fringeW[i] = fringe[i].width();
        fringeH[i] = fringe[i].height();
        if (fringeBits[i] == nullptr || fringeW[i] <= 0 || fringeH[i] <= 0) {
            return pixelated;
        }
    }

    constexpr float inv255 = 1.0f / 255.0f;
    const float invW = 1.0f / static_cast<float>(width);
    const float invH = 1.0f / static_cast<float>(height);

    // For every pixel of the effect, we consider four projections
    // to the fringe and sample a pixel from there.
    // Then a horizontal and vertical interpolation are calculated.
    std::array<std::array<float, 3>, 4> samples;

    for (int y = 0; y < height; ++y) {
        QRgb* const outRow = outBits + y * outStride;
        float const vertical = y * invH;
        float const minY = static_cast<float>(qMin(y, height - y)) * invH;
        for (int x = 0; x < width; ++x) {
            float const n = nextApproxNormal(colorNoiseStdDev);
            float const horizontal = x * invW;
            float const minX = static_cast<float>(qMin(x, width - x)) * invW;

            for (int i = 0; i < 4; ++i) {
                int const sx =
                  std::clamp(static_cast<int>(horizontal * fringeW[i] +
                                              nextApproxNormal(samplingStdDev)),
                             0,
                             fringeW[i] - 1);
                int const sy =
                  std::clamp(static_cast<int>(vertical * fringeH[i] +
                                              nextApproxNormal(samplingStdDev)),
                             0,
                             fringeH[i] - 1);
                QRgb const p = reinterpret_cast<const QRgb*>(
                  fringeBits[i] + sy * fringeStride[i])[sx];
                samples[i][0] = static_cast<float>(qRed(p)) * inv255;
                samples[i][1] = static_cast<float>(qGreen(p)) * inv255;
                samples[i][2] = static_cast<float>(qBlue(p)) * inv255;
            }

            // weights of the horizontal resp. vertical interpolation
            float const weight_h = minX - minY + 0.5f;
            float const weight_v = 1.0f - weight_h;

            // compute the weighted sum of the vertical and horizontal
            // interpolations
            std::array<int, 3> rgb = { 0, 0, 0 };
            for (int i = 0; i < 3; ++i) {
                float c =
                  // horizontal interpolation
                  weight_h * ((1 - horizontal) * samples[2][i] +
                              horizontal * samples[3][i])

                  // vertical interpolation
                  + weight_v * ((1 - vertical) * samples[0][i] +
                                vertical * samples[1][i])

                  // additional noise
                  + n;

                rgb[i] = static_cast<int>(0xff * c);
                rgb[i] = std::clamp(rgb[i], 0, 0xff);
            }
            outRow[x] = qRgb(rgb[0], rgb[1], rgb[2]);
        }
    }

    return pixelated;
}

void PixelateTool::drawSearchArea(QPainter& painter, const QPixmap& pixmap)
{
    Q_UNUSED(pixmap)
    painter.fillRect(boundingRect(), QBrush(Qt::black));
}

void PixelateTool::paintMousePreview(QPainter& painter,
                                     const CaptureContext& context)
{
    Q_UNUSED(context)
    Q_UNUSED(painter)
}

void PixelateTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}
