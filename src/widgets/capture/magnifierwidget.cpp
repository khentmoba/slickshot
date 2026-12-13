// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "magnifierwidget.h"

#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QShowEvent>
#include <cstring>

MagnifierWidget::MagnifierWidget(const QPixmap* p,
                                 const QColor& c,
                                 bool isSquare,
                                 QWidget* parent)
  : QWidget(parent)
  , m_square(isSquare)
  , m_color(c)
  , m_borderColor(c)
  , m_screenshot(p)
  , m_screenshotKey(p != nullptr ? p->cacheKey() : 0)
  , m_readoutFont([] {
      QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
      f.setPointSize(9);
      f.setBold(true);
      return f;
  }())
  , m_readoutMetrics(m_readoutFont)
{
    // Do not size from the parent here: it may not have its final size
    // yet (native resize after setScreen()). showEvent() sizes to the
    // parent then, and CaptureWidget::resizeEvent re-syncs afterwards.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    m_color.setAlpha(130);
}

QPoint MagnifierWidget::physicalPixelAt(const QPoint& logicalPos,
                                        qreal dpr,
                                        const QSize& physicalSize)
{
    if (physicalSize.isEmpty()) {
        return { 0, 0 };
    }
    const qreal scale = dpr > 0.0 ? dpr : 1.0;
    const int px =
      qBound(0, qRound(logicalPos.x() * scale), physicalSize.width() - 1);
    const int py =
      qBound(0, qRound(logicalPos.y() * scale), physicalSize.height() - 1);
    return { px, py };
}

QImage MagnifierWidget::samplePatch(const QPoint& centerPx, QColor& centerColor)
{
    // The screenshot is live (annotations are recomposited into it while the
    // user draws). If its cache key changed since we sampled, every cached
    // view - window image, patch and readout color - is stale.
    const qint64 key = m_screenshot != nullptr ? m_screenshot->cacheKey() : 0;
    if (key != m_screenshotKey) {
        m_screenshotKey = key;
        m_screenshotImage = QImage();
        m_cachedPatch = QImage();
        m_cachedLabel.clear();
        m_cachedLabelColor = QColor();
        m_patchValid = false;
    }

    // Reuse the last patch (and its center color) while the physical center
    // pixel is unchanged.
    if (m_patchValid && m_lastCenterPx == centerPx) {
        centerColor = m_cachedCenterColor;
        return m_cachedPatch;
    }

    if (m_screenshotImage.isNull() && m_screenshot != nullptr &&
        !m_screenshot->isNull()) {
        // Convert only the patch window around the cursor, not the whole
        // desktop: a full toImage() costs tens of MB of conversion on the
        // first magnifier show. The window follows the sampled pixel, so
        // the crop is re-taken whenever the cursor moves outside it.
        const int half = m_pixels / 2 + 2;
        const QRect window(
          centerPx.x() - half, centerPx.y() - half, 2 * half, 2 * half);
        const QRect clamped = window.intersected(m_screenshot->rect());
        if (!clamped.isNull()) {
            m_screenshotImage = m_screenshot->copy(clamped).toImage();
            if (m_screenshotImage.format() != QImage::Format_ARGB32 &&
                m_screenshotImage.format() != QImage::Format_RGB32 &&
                m_screenshotImage.format() !=
                  QImage::Format_ARGB32_Premultiplied) {
                m_screenshotImage =
                  m_screenshotImage.convertToFormat(QImage::Format_ARGB32);
            }
            m_screenshotImage.setDevicePixelRatio(1.0);
            m_screenshotImageOffset = clamped.topLeft();
        }
    }

    const QImage::Format patchFormat = !m_screenshotImage.isNull()
                                         ? m_screenshotImage.format()
                                         : QImage::Format_ARGB32;
    QImage patch(m_pixels, m_pixels, patchFormat);
    if (patch.isNull()) {
        // Allocation failure: scanLine() on a null image would be UB.
        return {};
    }
    patch.fill(Qt::black);
    m_cachedCenterColor = Qt::black;
    if (!m_screenshotImage.isNull()) {
        const int topLeftX = centerPx.x() - m_magPixels;
        const int topLeftY = centerPx.y() - m_magPixels;
        const QRect patchRect = QRect(topLeftX, topLeftY, m_pixels, m_pixels)
                                  .intersected(m_screenshot->rect());
        // If the cursor left the cached window, re-sample from the pixmap.
        if (patchRect.isEmpty() || !m_screenshotImage.rect()
                                      .translated(m_screenshotImageOffset)
                                      .contains(patchRect)) {
            m_screenshotImage = QImage();
            return samplePatch(centerPx, centerColor);
        }
        // Image-local source rect (m_screenshotImage covers only the cached
        // window starting at m_screenshotImageOffset); destinations are
        // patch-local, so both use the same local frame.
        const QRect srcRect =
          QRect(topLeftX, topLeftY, m_pixels, m_pixels)
            .intersected(
              m_screenshotImage.rect().translated(m_screenshotImageOffset))
            .translated(-m_screenshotImageOffset);
        if (!srcRect.isEmpty()) {
            const int dstX =
              srcRect.x() + m_screenshotImageOffset.x() - topLeftX;
            const int dstY =
              srcRect.y() + m_screenshotImageOffset.y() - topLeftY;
            const size_t rowBytes = static_cast<size_t>(srcRect.width()) * 4;
            for (int row = 0; row < srcRect.height(); ++row) {
                const uchar* srcRow =
                  m_screenshotImage.constScanLine(srcRect.y() + row) +
                  static_cast<qsizetype>(srcRect.x()) * 4;
                uchar* dstRow =
                  patch.scanLine(dstY + row) + static_cast<qsizetype>(dstX) * 4;
                std::memcpy(dstRow, srcRow, rowBytes);
            }
        }
        m_cachedCenterColor = patch.pixelColor(m_magPixels, m_magPixels);
    }
    centerColor = m_cachedCenterColor;
    m_cachedPatch = patch;
    m_lastCenterPx = centerPx;
    m_patchValid = true;
    return m_cachedPatch;
}

void MagnifierWidget::drawColorReadout(QPainter& painter,
                                       const QPointF& drawPos,
                                       const QColor& pixelColor)
{
    // The hex/RGB label only changes with the sampled color.
    if (m_cachedLabel.isEmpty() || m_cachedLabelColor != pixelColor) {
        m_cachedLabel = QStringLiteral("%1  %2,%3,%4")
                          .arg(pixelColor.name(QColor::HexRgb).toUpper())
                          .arg(pixelColor.red())
                          .arg(pixelColor.green())
                          .arg(pixelColor.blue());
        m_cachedLabelColor = pixelColor;
    }
    const QString& label = m_cachedLabel;

    painter.setFont(m_readoutFont);

    const int swatchSize = 10;
    const int padX = 8;
    const int padY = 5;
    const int gap = 6;
    const int pillW =
      padX * 2 + swatchSize + gap + m_readoutMetrics.horizontalAdvance(label);
    const int pillH = qMax(swatchSize, m_readoutMetrics.height()) + padY * 2;

    const qreal loupeHalf = (m_pixels * magZoom) / 2.0;
    qreal pillX = drawPos.x() - pillW / 2.0;
    pillX = qBound(4.0, pillX, static_cast<qreal>(width() - pillW - 4));

    qreal pillY = drawPos.y() + loupeHalf + 8.0;
    if (pillY + pillH > height() - 4) {
        pillY = drawPos.y() - loupeHalf - 8.0 - pillH;
    }

    const QRectF pillRect(pillX, pillY, pillW, pillH);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(QColor(24, 24, 27, 235));
    painter.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
    painter.drawRoundedRect(pillRect, 6.0, 6.0);

    const QRectF swatchRect(
      pillX + padX, pillY + (pillH - swatchSize) / 2.0, swatchSize, swatchSize);
    painter.setBrush(pixelColor);
    painter.setPen(QPen(QColor(255, 255, 255, 160), 1.0));
    painter.drawRoundedRect(swatchRect, 2.0, 2.0);

    painter.setPen(QColor(244, 244, 245));
    const QRectF textRect(swatchRect.right() + gap,
                          pillY,
                          pillW - padX * 2 - swatchSize - gap,
                          pillH);
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, label);
    painter.restore();
}

void MagnifierWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (QWidget* p = parentWidget()) {
        const QSize parentSize = p->size();
        if (!parentSize.isEmpty() && size() != parentSize) {
            setFixedSize(parentSize);
        }
    }
}

void MagnifierWidget::paintEvent(QPaintEvent*)
{
    if (m_screenshot == nullptr || m_screenshot->isNull() || size().isEmpty()) {
        return;
    }
    QPainter p(this);
    if (!p.isActive()) {
        return;
    }
    if (m_square) {
        drawMagnifier(p);
    } else {
        drawMagnifierCircle(p);
    }
}

void MagnifierWidget::drawMagnifierCircle(QPainter& painter)
{
    drawLoupe(painter, true);
}

void MagnifierWidget::drawMagnifier(QPainter& painter)
{
    drawLoupe(painter, false);
}

void MagnifierWidget::drawLoupe(QPainter& painter, bool circle)
{
    const QPoint translated = mapFromGlobal(QCursor::pos());
    const qreal dpr = m_screenshot->devicePixelRatio();
    const QPoint centerPx =
      physicalPixelAt(translated, dpr, m_screenshot->size());
    QColor centerColor;
    const QImage patch = samplePatch(centerPx, centerColor);

    const qreal loupeSize = m_pixels * magZoom;
    const qreal loupeHalf = loupeSize / 2.0;

    qreal drawPosX = translated.x() + m_magOffset + loupeHalf;
    if (drawPosX > width() - loupeHalf - 4) {
        drawPosX = translated.x() - m_magOffset - loupeHalf;
    }
    qreal drawPosY = translated.y() + m_magOffset + loupeHalf;
    if (drawPosY > height() - loupeHalf - 34) {
        drawPosY = translated.y() - m_magOffset - loupeHalf;
    }
    const QPointF drawPos(drawPosX, drawPosY);

    const QRectF loupeRect(
      drawPos.x() - loupeHalf, drawPos.y() - loupeHalf, loupeSize, loupeSize);
    const QRectF crossHairTop(drawPos.x() + magZoom * (-0.5),
                              drawPos.y() - magZoom * (m_magPixels + 0.5),
                              magZoom,
                              magZoom * m_magPixels);
    const QRectF crossHairRight(drawPos.x() + magZoom * 0.5,
                                drawPos.y() + magZoom * (-0.5),
                                magZoom * m_magPixels,
                                magZoom);
    const QRectF crossHairBottom(drawPos.x() + magZoom * (-0.5),
                                 drawPos.y() + magZoom * 0.5,
                                 magZoom,
                                 magZoom * m_magPixels);
    const QRectF crossHairLeft(drawPos.x() - magZoom * (m_magPixels + 0.5),
                               drawPos.y() + magZoom * (-0.5),
                               magZoom * m_magPixels,
                               magZoom);

    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    if (circle) {
        painter.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath path;
        path.addEllipse(drawPos, loupeHalf, loupeHalf);
        painter.setClipPath(path);
        painter.drawImage(loupeRect, patch);

        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        for (const auto& rect :
             { crossHairTop, crossHairRight, crossHairBottom, crossHairLeft }) {
            painter.fillRect(rect, m_color);
        }
        painter.setClipping(false);

        QPen pen(m_borderColor);
        pen.setWidth(4);
        painter.setPen(pen);
        painter.drawEllipse(drawPos, loupeHalf, loupeHalf);
    } else {
        const QRectF crossHairBorder = loupeRect.adjusted(-1, -1, 1, 1);
        painter.fillRect(crossHairBorder, m_borderColor);
        painter.drawImage(loupeRect, patch);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        for (const auto& rect :
             { crossHairTop, crossHairRight, crossHairBottom, crossHairLeft }) {
            painter.fillRect(rect, m_color);
        }
    }

    painter.restore();
    drawColorReadout(painter, drawPos, centerColor);
}
