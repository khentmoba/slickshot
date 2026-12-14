#include "colorgrabwidget.h"
#include "core/qguiappcurrentscreen.h"
#include "widgets/capture/overlaymessage.h"
#include "widgets/panel/sidepanelwidget.h"

#include <QApplication>
#include <QDebug>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QTimer>
#include <stdexcept>

// Width (= height) and zoom level of the widget before the user clicks
#define WIDTH1 77
#define ZOOM1 11
// Width (= height) and zoom level of the widget after the user clicks
#define WIDTH2 165
#define ZOOM2 15

// NOTE: WIDTH1(2) should be divisible by ZOOM1(2) for best precision.
//       WIDTH1 should be odd so the cursor can be centered on a pixel.

ColorGrabWidget::ColorGrabWidget(QPixmap* p, QWidget* parent)
  : QWidget(parent)
  , m_mousePressReceived(false)
  , m_extraZoomActive(false)
  , m_magnifierActive(false)
{
    if (p == nullptr) {
        throw std::logic_error("Pixmap must not be null");
    }
    // Keep a live pointer (not a copy) like the magnifier: the screenshot
    // is recomposed while annotating, and a by-value copy would sample
    // colors from the pre-change plate. Nulled by SidePanelWidget when the
    // capture is torn down; all uses null-check it.
    m_pixmapPtr = p;
    m_pixmapKey = p->cacheKey();
    setAttribute(Qt::WA_DeleteOnClose);
    // We don't need this widget to receive mouse events because we use
    // eventFilter on other objects that do
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_QuitOnClose, false);
    // On Windows: don't activate the widget so CaptureWidget remains active
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowFlags(Qt::BypassWindowManagerHint | Qt::WindowStaysOnTopHint |
                   Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    setMouseTracking(true);

    m_extraZoomTimer.setSingleShot(true);
    m_extraZoomTimer.setInterval(250);
    connect(&m_extraZoomTimer, &QTimer::timeout, this, [this]() {
        if (!m_extraZoomActive) {
            return;
        }
        if (!isVisible()) {
            show();
        } else {
            updateWidget();
        }
    });
    m_moveTimer.setSingleShot(true);
    m_moveTimer.setInterval(16);
    connect(&m_moveTimer, &QTimer::timeout, this, [this]() {
        if (m_grabActive && !m_extraZoomActive) {
            updateWidget();
        }
    });
}

ColorGrabWidget::~ColorGrabWidget()
{
    finalize();
}

void ColorGrabWidget::startGrabbing()
{
    if (m_grabActive) {
        return;
    }
    m_grabActive = true;
    m_color = getColorAtPoint(cursorPos());
    // NOTE: grabMouse() would prevent move events being received
    // With this method we just need to make sure that mouse press and release
    // events get consumed before they reach their target widget.
    // This is undone in finalize() / the destructor.
    qApp->setOverrideCursor(Qt::CrossCursor);
    qApp->installEventFilter(this);
    OverlayMessage::pushKeyMap(
      { { tr("Enter or Left Click"), tr("Accept color") },
        { tr("Hold Left Click"), tr("Precisely select color") },
        { tr("Space or Right Click"), tr("Toggle magnifier") },
        { tr("Esc"), tr("Cancel") } });
}

QColor ColorGrabWidget::color()
{
    return m_color;
}

bool ColorGrabWidget::eventFilter(QObject*, QEvent* event)
{
    // Consume shortcut events and handle key presses from whole app
    if (event->type() == QEvent::KeyPress ||
        event->type() == QEvent::Shortcut) {
        QKeySequence key = event->type() == QEvent::KeyPress
                             ? static_cast<QKeyEvent*>(event)->key()
                             : static_cast<QShortcutEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            emit grabAborted();
            finalize();
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            emit colorGrabbed(m_color);
            finalize();
        } else if (key == Qt::Key_Space && !m_extraZoomActive) {
            setMagnifierActive(!m_magnifierActive);
        }
        return true;
    } else if (event->type() == QEvent::MouseMove) {
        // NOTE: This relies on the fact that CaptureWidget tracks mouse moves

        // Resolve the cursor/screen once for this event: the checks below
        // would otherwise re-query the OS several times per move.
        const QPoint cursor = cursorPos();
        QScreen* screen = currentScreen();

        if (m_extraZoomActive && !geometry().contains(cursor)) {
            setExtraZoomActive(false);
            return true;
        }
        if (!m_extraZoomActive && !m_magnifierActive) {
            // This fixes an issue when the mouse leaves the zoom area before
            // the widget even appears.
            hide();
        }
        if (!m_extraZoomActive) {
            // Update only before the user clicks the mouse, after the mouse
            // press the widget remains static. Audit: coalesce the
            // top-level move + windowed re-copy to 16 ms; the color
            // sample below stays per-event (cached window only).
            if (!m_moveTimer.isActive()) {
                m_moveTimer.start();
            }
        }

        // Hide overlay message when cursor is over it
        OverlayMessage* overlayMsg = OverlayMessage::instance();
        if (overlayMsg != nullptr) {
            overlayMsg->setVisibility(
              !overlayMsg->rect().contains(overlayMsg->mapFromGlobal(cursor)));
        }

        m_color = getColorAtPoint(cursor, screen);
        emit colorUpdated(m_color);
        return true;
    } else if (event->type() == QEvent::MouseButtonPress) {
        m_mousePressReceived = true;
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->buttons() == Qt::RightButton) {
            setMagnifierActive(!m_magnifierActive);
        } else if (e->buttons() == Qt::LeftButton) {
            setExtraZoomActive(true);
        }
        return true;
    } else if (event->type() == QEvent::MouseButtonRelease) {
        if (!m_mousePressReceived) {
            // Do not consume event if it corresponds to the mouse press that
            // triggered the color grabbing in the first place. This prevents
            // focus issues in the capture widget when the color grabber is
            // closed.
            return false;
        }
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() == Qt::LeftButton && m_extraZoomActive) {
            m_color = getColorAtPoint(cursorPos(), currentScreen());
            emit colorGrabbed(m_color);
            finalize();
        }
        return true;
    } else if (event->type() == QEvent::MouseButtonDblClick) {
        return true;
    }
    return false;
}

void ColorGrabWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (!painter.isActive())
        return;
    painter.drawImage(QRectF(0, 0, width(), height()), m_previewImage);
}

void ColorGrabWidget::showEvent(QShowEvent*)
{
    updateWidget();
}

QPoint ColorGrabWidget::cursorPos() const
{
    QScreen* screen = currentScreen();
    // QCursor::pos(QScreen*) tolerates a null screen; fall back to the
    // plain call rather than relying on that (headless/no-monitor edge).
    return screen ? QCursor::pos(screen) : QCursor::pos();
}

/// @note The screenshot is in device pixels while the cursor is in logical
/// coordinates. Without this conversion the sampled color is off by the
/// scaling factor (e.g. at 200% the color of 50,50 is returned for 100,100).
QPoint ColorGrabWidget::physicalPixelAt(const QPoint& globalPos) const
{
    QPoint point = globalPos;
    if (QScreen* currentScreen = this->currentScreen()) {
        const qreal dpr = currentScreen->devicePixelRatio();
        if (dpr > 0.0) {
            // Round, don't truncate: matches MagnifierWidget::physicalPixelAt
            // so both samplers agree on the same device pixel at
            // fractional scales (125%/150%/175%).
            point = QPoint(
              qRound((globalPos.x() - currentScreen->geometry().x()) * dpr),
              qRound((globalPos.y() - currentScreen->geometry().y()) * dpr));
        }
    }
    // QPixmap::copy() takes device pixels; clamp to the screenshot's physical
    // extent so edge cursors cannot sample outside the captured image.
    // QPixmap::size() is already in device pixels.
    if (m_pixmapPtr == nullptr) {
        return point;
    }
    const QSize physicalSize = m_pixmapPtr->size();
    if (!physicalSize.isEmpty()) {
        point.setX(qBound(0, point.x(), physicalSize.width() - 1));
        point.setY(qBound(0, point.y(), physicalSize.height() - 1));
    }
    return point;
}

const QImage& ColorGrabWidget::cachedImage(const QPoint& physicalCenter) const
{
    // The screenshot is live (annotations are recomposited into it). If its
    // cache key changed since we sampled, the cached window is stale.
    // After teardown invalidation the cache is empty (setPixmapPtr clears
    // it), so this returns a null image and getColorAtPoint() samples
    // nothing instead of a stale pre-teardown color.
    if (m_pixmapPtr == nullptr) {
        return m_cachedImage;
    }
    const qint64 key = m_pixmapPtr->cacheKey();
    if (key != m_pixmapKey) {
        m_pixmapKey = key;
        m_cachedImage = QImage();
        m_cachedImageOffset = QPoint();
    }
    // Convert only a window around the cursor, not the whole desktop: the
    // old code called toImage() on the first mouse move, a full GPU->CPU
    // conversion of a multi-4K/DPR-2 desktop on the UI thread. The
    // magnifier already solved this with a windowed copy; mirror it.
    // Audit: the window was +/-256 px (513x513, ~1 MB) re-copied from the
    // GPU pixmap on every mouse move that left the cached window. The
    // largest region ever read out of the cache is updateWidget()'s
    // preview sourceRect -- WIDTH2/ZOOM2 = 165/15 = 11 px wide -- so a
    // +/-32 px sampling window (65x65) covers every read with margin
    // while cutting the per-move copy ~60x.
    const QRect window = QRect(physicalCenter, QSize(1, 1))
                           .adjusted(-32, -32, 32, 32)
                           .intersected(m_pixmapPtr->rect());
    // Audit D5: recenter only when the requested window leaves the cached
    // one (like the magnifier). The old offset-equality clause forced a
    // fresh copy on EVERY mouse move, defeating the cache.
    if (m_cachedImage.isNull() ||
        !QRect(m_cachedImageOffset, m_cachedImage.size()).contains(window)) {
        m_cachedImage = m_pixmapPtr->copy(window).toImage();
        if (m_cachedImage.format() != QImage::Format_ARGB32 &&
            m_cachedImage.format() != QImage::Format_RGB32 &&
            m_cachedImage.format() != QImage::Format_ARGB32_Premultiplied) {
            m_cachedImage =
              m_cachedImage.convertToFormat(QImage::Format_ARGB32);
        }
        if (!m_cachedImage.isNull()) {
            m_cachedImage.setDevicePixelRatio(1.0);
        }
        m_cachedImageOffset = window.topLeft();
    }
    return m_cachedImage;
}

/// @note The point is in screen coordinates. The single-argument overload
/// exists for callers that did not resolve the screen for this event; the
/// two-argument one lets eventFilter reuse its already-resolved screen.
QColor ColorGrabWidget::getColorAtPoint(const QPoint& p) const
{
    return getColorAtPoint(p, currentScreen());
}

QColor ColorGrabWidget::getColorAtPoint(const QPoint& p, QScreen* screen) const
{
    Q_UNUSED(screen);
    if (m_extraZoomActive && geometry().contains(p)) {
        const QPoint point = mapFromGlobal(p);
        // we divide coordinate-wise to avoid rounding to nearest
        const QPoint samplePt(point.x() / ZOOM2, point.y() / ZOOM2);
        if (!m_previewImage.isNull() &&
            m_previewImage.rect().contains(samplePt)) {
            return m_previewImage.pixel(samplePt);
        }
    }
    const QPoint point = physicalPixelAt(p);
    const QImage& img = cachedImage(point);
    if (img.isNull()) {
        return QColor();
    }
    const QPoint local = point - m_cachedImageOffset;
    if (!img.rect().contains(local)) {
        return QColor();
    }
    return img.pixel(local);
}

void ColorGrabWidget::setExtraZoomActive(bool active)
{
    m_extraZoomActive = active;
    m_extraZoomTimer.stop();
    if (!active && !m_magnifierActive) {
        hide();
    } else if (active) {
        m_extraZoomTimer.start();
    }
}

void ColorGrabWidget::setMagnifierActive(bool active)
{
    m_magnifierActive = active;
    setVisible(active);
}

QScreen* ColorGrabWidget::currentScreen() const
{
    // Sampling path: a miss must not fall back to the primary screen (its
    // geometry/DPR would sample the wrong pixel) nor log per mouse move.
    return QGuiAppCurrentScreen().currentScreenOrNull();
}

void ColorGrabWidget::updateWidget()
{
    int width = m_extraZoomActive ? WIDTH2 : WIDTH1;
    float zoom = m_extraZoomActive ? ZOOM2 : ZOOM1;
    // Set window size and move its center to the mouse cursor
    QRect rect(0, 0, width, width);

    const QPoint realCursorPos = cursorPos();
    const QPoint adjustedCursorPos = physicalPixelAt(realCursorPos);

    // DPR conversion is handled by physicalPixelAt() on all platforms.

    rect.moveCenter(realCursorPos);
    setGeometry(rect);
    // Store a zoomed-in section around the cursor from the cached CPU image
    // (windowed copy in screenshot coordinates, translated to image-local).
    QRect sourceRect(0, 0, width / zoom, width / zoom);
    sourceRect.moveCenter(adjustedCursorPos);
    const QImage& img = cachedImage(adjustedCursorPos);
    const QRect localRect = sourceRect.translated(-m_cachedImageOffset);
    m_previewImage =
      img.isNull() ? QImage() : img.copy(localRect.intersected(img.rect()));
    // Repaint
    update();
}

void ColorGrabWidget::finalize()
{
    m_extraZoomTimer.stop();
    m_moveTimer.stop();
    if (!m_grabActive) {
        return;
    }
    m_grabActive = false;
    if (qApp != nullptr) {
        qApp->removeEventFilter(this);
        qApp->restoreOverrideCursor();
    }
    OverlayMessage::pop();
    close();
}
