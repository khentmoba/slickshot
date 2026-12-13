#pragma once

#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPixmap>
#include <QWidget>

class MagnifierWidget : public QWidget
{
    Q_OBJECT
public:
    // The constructor takes a POINTER to the live screenshot, not a copy:
    // after annotations are drawn the loupe must sample the current
    // composite, and a by-value pixmap would pin the clean plate forever.
    // A null pointer is tolerated (the loupe simply paints nothing).
    explicit MagnifierWidget(const QPixmap* p,
                             const QColor& c,
                             bool isSquare,
                             QWidget* parent = nullptr);

    // Audit: nulled by CaptureWidget at the top of its destructor while
    // m_context is still alive, so paint/sampling can never dereference a
    // freed screenshot during teardown ordering.
    void setScreenshotPtr(const QPixmap* p) { m_screenshot = p; }

    static QPoint physicalPixelAt(const QPoint& logicalPos,
                                  qreal dpr,
                                  const QSize& physicalSize);

    // How far, in logical pixels, the loupe and its color readout reach from
    // the cursor. The capture window repaints only this box around the cursor.
    static constexpr int reach = 240;

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    const int m_magPixels = 8;
    const int m_magOffset = 16;
    const int magZoom = 10;
    const int m_pixels = 2 * m_magPixels + 1;
    bool m_square;
    QColor m_color;
    QColor m_borderColor;
    // Not owned: points at CaptureWidget's m_context.screenshot member.
    const QPixmap* m_screenshot = nullptr;
    // cacheKey of the screenshot the cached window/patch were sampled from;
    // a mismatch invalidates both caches (annotations changed the image).
    qint64 m_screenshotKey = 0;
    QImage m_screenshotImage;
    // Top-left of m_screenshotImage inside m_screenshot: only the patch
    // window around the cursor is converted, not the whole desktop.
    QPoint m_screenshotImageOffset;

    // Cached readout font/metrics, sampled patch and color label, reused
    // across mouse moves instead of being rebuilt on every paint.
    QFont m_readoutFont;
    QFontMetrics m_readoutMetrics;
    QPoint m_lastCenterPx;
    QImage m_cachedPatch;
    QColor m_cachedCenterColor;
    QString m_cachedLabel;
    QColor m_cachedLabelColor;
    bool m_patchValid = false;

    QImage samplePatch(const QPoint& centerPx, QColor& centerColor);
    void drawColorReadout(QPainter& painter,
                          const QPointF& drawPos,
                          const QColor& pixelColor);
    void drawLoupe(QPainter& painter, bool circle);
    void drawMagnifier(QPainter& painter);
    void drawMagnifierCircle(QPainter& painter);
};
