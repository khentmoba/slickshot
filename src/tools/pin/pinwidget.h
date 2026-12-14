// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QTimer>
#include <QWidget>

class QLabel;
class QVBoxLayout;
class QGestureEvent;
class QPinchGesture;
class QGraphicsDropShadowEffect;

class PinWidget : public QWidget
{
    Q_OBJECT
public:
    explicit PinWidget(const QPixmap& pixmap,
                       const QRect& geometry,
                       QWidget* parent = nullptr);

    // Audit D5: approximate retained bytes (original + rotated current
    // full-resolution pixmaps), independent of the (possibly zoomed-out)
    // window size. Used by FlameshotDaemon's pin byte-budget eviction.
    qint64 retainedBytes() const;

protected:
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

    bool event(QEvent* event) override;

private slots:
    // Slots (not plain privates) so the context-menu connections and
    // QMetaObject lookups share one invokable path.
    void rotateLeft();
    void rotateRight();

private:
    bool gestureEvent(QGestureEvent* event);
    bool scrollEvent(QWheelEvent* e);
    void pinchTriggered(QPinchGesture*);
    void closePin();
    void updatePixmap();
    void renderPixmap(Qt::TransformationMode mode);
    void finishZoom();
    // Audit: smooth-scale the settled zoom on the thread pool.
    void finishZoomAsync();

    void increaseOpacity();
    void decreaseOpacity();
    void setShadowEnabled(bool enabled);

    const QPixmap m_originalPixmap;
    QPixmap m_pixmap;
    QSize m_displaySize;
    QVBoxLayout* m_layout;
    QLabel* m_label;
    QGraphicsDropShadowEffect* m_shadowEffect;
    QColor m_baseColor;

    bool m_expanding{ false };
    bool m_antialiasingPinZoom{ false };
    // True until the first showEvent() initial-render fix-up ran.
    bool m_firstShow{ true };
    qreal m_scaleFactor{ 1 };
    qreal m_opacity{ 1 };
    unsigned int m_rotateFactor{ 0 };
    qreal m_currentStepScaleFactor{ 1 };
    QTimer m_updateTimer;
    QTimer m_qualityTimer;
    // Pool smooth-scale for finishZoom; guarded so a superseded or
    // destroyed pin never touches a stale label.
    QFutureWatcher<QImage> m_zoomWatcher;
    int m_zoomGeneration = 0;

private slots:
    void showContextMenu(const QPoint& pos);
    void copyToClipboard();
    void saveToFile();
    void edit();
};
