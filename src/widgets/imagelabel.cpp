// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// This code is a modified version of the KDE software Spectacle
// /src/Gui/KSImageWidget.cpp commit cbbd6d45f6426ccbf1a82b15fdf98613ccccbbe9

#include "imagelabel.h"

ImageLabel::ImageLabel(QWidget* parent)
  : QLabel(parent)
  , m_pixmap(QPixmap())
{
    m_DSEffect = new QGraphicsDropShadowEffect(this);

    m_DSEffect->setBlurRadius(5);
    m_DSEffect->setOffset(0);
    m_DSEffect->setColor(QColor(Qt::black));

    setGraphicsEffect(m_DSEffect);
    setCursor(Qt::OpenHandCursor);
    setAlignment(Qt::AlignCenter);
    setMinimumSize(size());
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(150);
    connect(
      &m_settleTimer, &QTimer::timeout, this, &ImageLabel::settleSmoothPixmap);
}

void ImageLabel::setScreenshot(const QPixmap& pixmap)
{
    m_pixmap = pixmap;
    const QString tooltip =
      QStringLiteral("%1x%2 px").arg(m_pixmap.width(), m_pixmap.height());
    setToolTip(tooltip);
    setScaledPixmap();
}

void ImageLabel::setScaledPixmap(Qt::TransformationMode mode)
{
    // Use this window's own screen DPR, not the primary screen's: on a
    // mixed-DPI setup qApp->devicePixelRatio() tags the preview with the
    // wrong ratio and resamples it incorrectly (PinWidget does the same).
    const qreal scale = devicePixelRatioF();
    QPixmap scaledPixmap =
      m_pixmap.scaled(size() * scale, Qt::KeepAspectRatio, mode);
    scaledPixmap.setDevicePixelRatio(scale);
    setPixmap(scaledPixmap);
}

void ImageLabel::settleSmoothPixmap()
{
    setScaledPixmap(Qt::SmoothTransformation);
}

// drag handlers

void ImageLabel::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragStartPosition = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void ImageLabel::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        setCursor(Qt::OpenHandCursor);
    }
}

void ImageLabel::mouseMoveEvent(QMouseEvent* event)
{
    if (!(event->buttons() & Qt::LeftButton)) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const int dragThreshold =
      QGuiApplication::styleHints()->startDragDistance();
#else
    // startDragDistance() is Qt 6.5+; keep the 6.4 floor with the same
    // fallback the platform settings framework uses.
    const int dragThreshold = 10;
#endif
    if ((event->pos() - m_dragStartPosition).manhattanLength() <
        dragThreshold) {
        return;
    }
    setCursor(Qt::OpenHandCursor);
    emit dragInitiated();
}

// resize handler
void ImageLabel::resizeEvent(QResizeEvent* event)
{
    Q_UNUSED(event)
    // Audit: a full-resolution SmoothTransformation per resize tick
    // (every splitter-drag event) is the expensive path. Fast-scale
    // during the drag and render smooth once it settles.
    setScaledPixmap(Qt::FastTransformation);
    m_settleTimer.start();
}
