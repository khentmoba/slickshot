#pragma once

#include <QImage>
#include <QTimer>
#include <QWidget>

class QScreen;
class SidePanelWidget;
class OverlayMessage;

class ColorGrabWidget : public QWidget
{
    Q_OBJECT
public:
    ColorGrabWidget(QPixmap* p, QWidget* parent = nullptr);
    ~ColorGrabWidget() override;

    void startGrabbing();

    // Audit: called by the owning side panel when the capture (and its
    // screenshot pixmap) is destroyed mid-grab, so the app-wide event
    // filter stops dereferencing freed memory. Clearing the cached
    // window/key/offset with the pointer matters too: cachedImage()
    // returns the stale image when the pointer is null, so a late
    // app-wide filter event could otherwise hand back a pre-teardown
    // color sampled from the dead screenshot.
    void setPixmapPtr(const QPixmap* p)
    {
        m_pixmapPtr = p;
        if (p == nullptr) {
            m_pixmapKey = 0;
            m_cachedImage = QImage();
            m_cachedImageOffset = QPoint();
            m_previewImage = QImage();
        }
    }

    QColor color();

    // Maps a global logical cursor position to a pixel in the screenshot.
    QPoint physicalPixelAt(const QPoint& globalPos) const;
    // Samples the screenshot at a global logical position. Public so tests
    // can prove the teardown invalidation above leaves nothing stale to
    // serve (finding 5); production sampling goes through the event filter.
    QColor getColorAtPoint(const QPoint& point) const;

signals:
    void colorUpdated(const QColor& color);
    void colorGrabbed(const QColor& color);
    void grabAborted();

private:
    bool eventFilter(QObject* obj, QEvent* event) override;
    void paintEvent(QPaintEvent* e) override;
    void showEvent(QShowEvent* event) override;

    QPoint cursorPos() const;
    // Reused across the per-move queries in one event: resolve the current
    // screen once (QGuiAppCurrentScreen does a cursor read + screen lookup)
    // instead of once per cursorPos()/physicalPixelAt() call.
    QScreen* currentScreen() const;
    QColor getColorAtPoint(const QPoint& point, QScreen* screen) const;
    void setExtraZoomActive(bool active);
    void setMagnifierActive(bool active);
    void updateWidget();
    void finalize();

    // Windowed CPU copy of the screenshot around the cursor (like the
    // magnifier), refreshed when the cursor leaves it; never a full-desktop
    // toImage() conversion on the UI thread.
    const QImage& cachedImage(const QPoint& physicalCenter) const;

    // Not owned (audit: guarded): points at CaptureWidget's
    // m_context.screenshot member, which is recomposed live while the user
    // annotates. Holding a copy would pin the pre-change plate, so sample
    // colors could go stale; the cache key records which version the cache
    // was built from. The grabber is parented to the side panel (a capture
    // child) and SidePanelWidget nulls this pointer on destruction, so the
    // app-wide event filter can never dereference freed memory.
    const QPixmap* m_pixmapPtr = nullptr;
    mutable qint64 m_pixmapKey = 0;
    mutable QImage m_cachedImage;
    // Top-left of m_cachedImage inside the live pixmap (device pixels).
    mutable QPoint m_cachedImageOffset;
    QImage m_previewImage;
    QColor m_color;
    QTimer m_extraZoomTimer;
    // Audit: coalesces per-move widget motion/refresh to display rate
    // (16 ms). Color sampling per move is cheap (cached window) and
    // stays immediate; only setGeometry + the windowed CPU re-copy move
    // to the timer, avoiding a top-level move and a GPU->CPU readback
    // on every ~1000 Hz digitizer event. The timer tick rereads the
    // cursor via updateWidget(), so no pending-event state is kept.
    QTimer m_moveTimer;

    bool m_mousePressReceived;
    bool m_extraZoomActive;
    bool m_magnifierActive;
    bool m_grabActive{ false };
};
