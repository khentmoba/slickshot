// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "pinwidget.h"
#include "core/flameshotdaemon.h"
#include "core/qguiappcurrentscreen.h"
#include "utils/confighandler.h"
#include "utils/geometryutils.h"
#include "utils/globalvalues.h"
#include "utils/screenshotsaver.h"
#include <QPointer>

#include <QFuture>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QPinchGesture>
#include <QScreen>
#include <QShortcut>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>
#include <QtConcurrentRun>

namespace {
// Audit: the virtual-desktop extent is the UNION of screen geometries,
// not the component-wise max of individual screen sizes. The old
// `expandedTo(screen->size())` loop capped stacked monitors (2x
// 1920x1080 -> 2160 tall) at a single screen's height, so the first
// wheel notch shrank a tall pin to the wrong ceiling. One helper shared
// by the ctor, scroll, updatePixmap and pinch paths.
QSize desktopUnionSize()
{
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    return desktop.size();
}
constexpr int MARGIN = 7;
constexpr int BLUR_RADIUS = 2 * MARGIN;
constexpr qreal STEP = 0.03;
constexpr qreal MIN_SIZE = 100.0;
constexpr qreal MAX_SCALE_FACTOR = 8.0;
constexpr qreal MAX_PIN_DIMENSION = 16384.0;
constexpr int ZOOM_SETTLE_INTERVAL = 150;
}

PinWidget::PinWidget(const QPixmap& pixmap,
                     const QRect& geometry,
                     QWidget* parent)
  : QWidget(parent)
  , m_originalPixmap(pixmap)
  , m_pixmap(pixmap)
  // m_displaySize is computed once in the ctor body and shared with the
  // geometry clamp below (the initializer-list copy was a second full
  // screen iteration on the pin path).
  , m_layout(new QVBoxLayout(this))
  , m_label(new QLabel())
  , m_shadowEffect(new QGraphicsDropShadowEffect(this))
{
    setWindowIcon(QIcon(GlobalValues::iconPath()));
    setWindowFlags(Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint |
                   Qt::Dialog);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("slickshot-pin");
    ConfigHandler conf;
    m_baseColor = conf.uiColor();
    QString closePinnedCaptureShortcut =
      conf.shortcut("TYPE_CLOSE_ACTIVE_PIN_WINDOW");

    // Coalesce zoom events and update geometry before the next paint.
    // Audit P6: the timer was single-shot with no interval, so start()
    // fired on the next event-loop turn and barely coalesced anything --
    // every wheel notch rescaled the full-resolution source pixmap.
    // 16 ms coalesces a wheel burst into one scale per frame.
    m_updateTimer.setSingleShot(true);
    m_updateTimer.setInterval(16);
    connect(&m_updateTimer, &QTimer::timeout, this, &PinWidget::updatePixmap);
    m_qualityTimer.setSingleShot(true);
    m_qualityTimer.setInterval(ZOOM_SETTLE_INTERVAL);
    connect(&m_qualityTimer, &QTimer::timeout, this, &PinWidget::finishZoom);
    connect(&m_zoomWatcher, &QFutureWatcher<QImage>::finished, this, [this]() {
        // Drop results superseded by any newer render. renderPixmap()
        // bumps m_zoomGeneration, and finishZoomAsync() stamps the
        // watcher property with the generation its scale started at;
        // a mismatch means a fast render, a rotate, or a newer settle
        // already installed fresher pixels.
        const int applied = m_zoomWatcher.property("pinGeneration").toInt();
        if (applied != m_zoomGeneration) {
            return;
        }
        const QImage smoothed = m_zoomWatcher.result();
        if (smoothed.isNull() || m_label == nullptr) {
            return;
        }
        QPixmap pix = QPixmap::fromImage(smoothed);
        pix.setDevicePixelRatio(m_label->devicePixelRatioF());
        m_label->setPixmap(pix);
    });

    m_layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);

    m_shadowEffect->setColor(QColor(0, 0, 0, 160));
    m_shadowEffect->setBlurRadius(BLUR_RADIUS);
    m_shadowEffect->setOffset(0, 0);
    setGraphicsEffect(m_shadowEffect);
    m_shadowEffect->setEnabled(conf.pinShadow());
    m_antialiasingPinZoom = conf.antialiasingPinZoom();
    setWindowOpacity(m_opacity);

    // Do NOT set the full-resolution pixmap here: QLabel derives its
    // minimum size from the pixmap's logical size, so showing the window
    // would enforce full-pixmap dimensions and defeat the clamped
    // geometry set below (e.g. a multi-monitor pin opening thousands of
    // pixels wide). The scaled pixmap is rendered below at the clamped
    // geometry; see the initial render after setGeometry().
    m_layout->addWidget(m_label);

    new QShortcut(
      QKeySequence(closePinnedCaptureShortcut), this, SLOT(close()));
    new QShortcut(Qt::Key_Escape, this, SLOT(close()));

    // Audit F3: full/instant captures pass an empty selection; the direct
    // daemon path has no readPin fix-up, so fall back to the pixmap size
    // (mirroring readPin) instead of a 14x14 window at (-7,-7).
    QRect pinGeometry = geometry;
    // Audit: sanitize every path (direct instance + IPC) here, mirroring
    // readPin: derive logical size from the effective desktop ratio so a
    // DPR-1.0 multi-monitor composite is not sized in physical pixels, and
    // clamp to the virtual desktop so no gigantic/off-screen pin window.
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    const qreal effectiveDpr =
      !desktop.isEmpty()
        ? GeometryUtils::effectiveDesktopPixelRatio(pixmap, desktop)
        : pixmap.devicePixelRatio();
    const QSize logical =
      GeometryUtils::logicalSize(pixmap.size(), effectiveDpr);
    m_displaySize = logical;
    if (!pinGeometry.isValid() || pinGeometry.width() <= 0 ||
        pinGeometry.height() <= 0) {
        QScreen* screen = QGuiAppCurrentScreen().currentScreen();
        const QPoint cursorScreenOrigin =
          screen ? screen->geometry().topLeft() : QPoint(0, 0);
        pinGeometry = QRect(cursorScreenOrigin, logical);
    }
    if (!desktop.isEmpty() && !logical.isEmpty()) {
        // Bound the size to the desktop (and the logical pixmap size for
        // oversized advertised geometry) and keep the pin fully on-screen
        // instead of a gigantic/clipped window. Partially off-screen pins
        // with a valid origin are pulled in from the offending edge.
        const int width = qBound(
          1, qMin(pinGeometry.width(), logical.width()), desktop.width());
        const int height = qBound(
          1, qMin(pinGeometry.height(), logical.height()), desktop.height());
        pinGeometry.setSize(QSize(width, height));
        if (pinGeometry.x() < desktop.left() ||
            pinGeometry.x() + width > desktop.right() + 1) {
            pinGeometry.moveLeft(qBound(
              desktop.left(), pinGeometry.x(), desktop.right() + 1 - width));
        }
        if (pinGeometry.y() < desktop.top() ||
            pinGeometry.y() + height > desktop.bottom() + 1) {
            pinGeometry.moveTop(qBound(
              desktop.top(), pinGeometry.y(), desktop.bottom() + 1 - height));
        }
    }
    setGeometry(pinGeometry.adjusted(-MARGIN, -MARGIN, MARGIN, MARGIN));
    // Adopt the clamped geometry as the display size so the first render
    // matches the window instead of the full pixmap. The label's rect is
    // contents minus the layout margins; rendering to the full contents
    // would overshoot by 2*MARGIN and grow the window to minimumSize on
    // show. Rendering here (before the first show) keeps the layout
    // minimum at the pin size. setScaledContents is not an option: the
    // zoom path (renderPixmap) re-renders explicitly.
    {
        const QSize labelSize =
          contentsRect().marginsRemoved(m_layout->contentsMargins()).size();
        if (!labelSize.isEmpty()) {
            m_displaySize =
              QSize(qMax(1, labelSize.width()), qMax(1, labelSize.height()));
        }
        renderPixmap(Qt::FastTransformation);
    }

    // Pinch gestures are delivered from touch events; without accepting them
    // the gesture never reaches this widget on touch-enabled devices.
    setAttribute(Qt::WA_AcceptTouchEvents);
    grabGesture(Qt::PinchGesture);

    this->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(this,
            &QWidget::customContextMenuRequested,
            this,
            &PinWidget::showContextMenu);

    connect(
      ConfigHandler::getInstance(), &ConfigHandler::fileChanged, this, [this] {
          ConfigHandler updatedConf;
          m_shadowEffect->setEnabled(updatedConf.pinShadow());
          m_antialiasingPinZoom = updatedConf.antialiasingPinZoom();
      });
}

qint64 PinWidget::retainedBytes() const
{
    // Audit D5: PinWidget retains BOTH the original and the (possibly
    // rotated) current full-resolution pixmaps regardless of window/zoom
    // size, so the byte budget must be estimated from the retained
    // pixmaps, not the display size (which collapses when zoomed out).
    const auto pixmapBytes = [](const QPixmap& pm) -> qint64 {
        return static_cast<qint64>(pm.width()) * pm.height() * 4;
    };
    return pixmapBytes(m_originalPixmap) + pixmapBytes(m_pixmap);
}

void PinWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    // The ctor already rendered at the clamped geometry; re-render on
    // first show only with the now-known screen DPR (the ctor may have
    // run before the window was associated with its screen). Later shows
    // (e.g. save-to-file hide/show) keep the label's current pixmap, so
    // smooth zoom quality is not reset.
    if (!m_firstShow) {
        return;
    }
    m_firstShow = false;
    renderPixmap(Qt::FastTransformation);
}

void PinWidget::setShadowEnabled(bool enabled)
{
    m_shadowEffect->setEnabled(enabled);

    const int margin = enabled ? MARGIN : 0;
    const QMargins wanted(margin, margin, margin, margin);
    const QMargins current = m_layout->contentsMargins();
    if (current == wanted) {
        return;
    }

    const QRect content = geometry().marginsRemoved(current);
    m_layout->setContentsMargins(wanted);
    setGeometry(content.marginsAdded(wanted));
}

void PinWidget::closePin()
{
    update();
    close();
}
bool PinWidget::scrollEvent(QWheelEvent* event)
{
    const auto phase = event->phase();
    if (phase == Qt::ScrollPhase::ScrollUpdate
#if defined(Q_OS_UNIX) || defined(Q_OS_WINDOWS)
        || phase == Qt::ScrollPhase::NoScrollPhase
#endif
    ) {
        const auto angle = event->angleDelta();
        if (angle.y() == 0) {
            return true;
        }
        const qreal nextStep = angle.y() > 0 ? m_currentStepScaleFactor + STEP
                                             : m_currentStepScaleFactor - STEP;
        const qreal iw = qMax<qreal>(1.0, m_pixmap.width());
        const qreal ih = qMax<qreal>(1.0, m_pixmap.height());
        const qreal baseScale = qMax<qreal>(0.001, m_scaleFactor);
        const qreal minScale = qMin(MIN_SIZE / iw, MIN_SIZE / ih) / baseScale;
        // Review D6: same desktop bound as updatePixmap()'s display clamp,
        // so the step accumulator cannot park past the ceiling here.
        const QSize desktopSize = desktopUnionSize();
        const qreal desktopW = desktopSize.isEmpty() ? qreal(MAX_PIN_DIMENSION)
                                                     : desktopSize.width();
        const qreal desktopH = desktopSize.isEmpty() ? qreal(MAX_PIN_DIMENSION)
                                                     : desktopSize.height();
        const qreal maxDimW = qMin<qreal>(
          maximumWidth(),
          qMin<qreal>(qMin(iw * MAX_SCALE_FACTOR, MAX_PIN_DIMENSION),
                      desktopW));
        const qreal maxDimH = qMin<qreal>(
          maximumHeight(),
          qMin<qreal>(qMin(ih * MAX_SCALE_FACTOR, MAX_PIN_DIMENSION),
                      desktopH));
        const qreal maxScale = qMin(maxDimW / iw, maxDimH / ih) / baseScale;
        m_currentStepScaleFactor =
          qBound(qMin(minScale, maxScale), nextStep, qMax(minScale, maxScale));
        m_expanding = m_currentStepScaleFactor >= 1.0;
    }
#if defined(Q_OS_MACOS)
    // ScrollEnd is currently supported only on Mac OSX
    if (phase == Qt::ScrollPhase::ScrollEnd) {
#else
    // Non-macOS: fold the accumulated step into scaleFactor only when a
    // genuine scroll-end signal arrives. Continuous phases
    // (ScrollUpdate, and NoScrollPhase on Windows/Unix where wheel events
    // carry no phase) already took the first branch above and must not
    // fold here — folding on every such event would compound the step on
    // each wheel tick. Zoom still appears meanwhile because updatePixmap()
    // multiplies step x scaleFactor.
    else if (phase == Qt::ScrollPhase::ScrollEnd ||
             phase == Qt::ScrollPhase::ScrollBegin) {
#endif
        m_scaleFactor *= m_currentStepScaleFactor;
        m_currentStepScaleFactor = 1.0;
        m_expanding = false;
    }

    m_qualityTimer.stop();
    m_updateTimer.start();
    return true;
}

void PinWidget::enterEvent(QEnterEvent*)
{
    m_shadowEffect->setColor(m_baseColor);
}

void PinWidget::leaveEvent(QEvent*)
{
    m_shadowEffect->setColor(QColor(0, 0, 0, 160));
}

void PinWidget::mousePressEvent(QMouseEvent* e)
{
    if (QWindow* window = windowHandle(); window != nullptr) {
        window->startSystemMove();
        return;
    }
}

void PinWidget::mouseMoveEvent(QMouseEvent* e) {}

void PinWidget::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_0) {
        m_opacity = 1.0;
    } else if (event->key() == Qt::Key_9) {
        m_opacity = 0.9;
    } else if (event->key() == Qt::Key_8) {
        m_opacity = 0.8;
    } else if (event->key() == Qt::Key_7) {
        m_opacity = 0.7;
    } else if (event->key() == Qt::Key_6) {
        m_opacity = 0.6;
    } else if (event->key() == Qt::Key_5) {
        m_opacity = 0.5;
    } else if (event->key() == Qt::Key_4) {
        m_opacity = 0.4;
    } else if (event->key() == Qt::Key_3) {
        m_opacity = 0.3;
    } else if (event->key() == Qt::Key_2) {
        m_opacity = 0.2;
    } else if (event->key() == Qt::Key_1) {
        m_opacity = 0.1;
    }

    setWindowOpacity(m_opacity);
}
bool PinWidget::gestureEvent(QGestureEvent* event)
{
    if (QGesture* pinch = event->gesture(Qt::PinchGesture)) {
        pinchTriggered(static_cast<QPinchGesture*>(pinch));
    }
    return true;
}

void PinWidget::rotateLeft()
{
    m_rotateFactor = (m_rotateFactor + 3) % 4;
    // Audit (review D9): the source pixmap is swapped here; invalidate
    // any in-flight pool smooth-scale so pre-rotation pixels cannot be
    // installed over the rotated render.
    ++m_zoomGeneration;
    m_pixmap =
      m_originalPixmap.transformed(QTransform().rotate(90 * m_rotateFactor));
    // Audit: transformed() resets the DPR; without restoring it the
    // rotated pin jumps size at 150-200% (updatePixmap divides by DPR).
    m_pixmap.setDevicePixelRatio(m_originalPixmap.devicePixelRatio());
    m_qualityTimer.stop();
    m_updateTimer.start();
}

void PinWidget::rotateRight()
{
    m_rotateFactor = (m_rotateFactor + 1) % 4;
    ++m_zoomGeneration;
    m_pixmap =
      m_originalPixmap.transformed(QTransform().rotate(90 * m_rotateFactor));
    m_pixmap.setDevicePixelRatio(m_originalPixmap.devicePixelRatio());
    m_qualityTimer.stop();
    m_updateTimer.start();
}

void PinWidget::increaseOpacity()
{
    m_opacity += 0.1;
    if (m_opacity > 1.0) {
        m_opacity = 1.0;
    }
    setWindowOpacity(m_opacity);
}

void PinWidget::decreaseOpacity()
{
    m_opacity -= 0.1;
    if (m_opacity < 0.0) {
        m_opacity = 0.0;
    }

    setWindowOpacity(m_opacity);
}

bool PinWidget::event(QEvent* event)
{
    if (event->type() == QEvent::Gesture) {
        return gestureEvent(static_cast<QGestureEvent*>(event));
    } else if (event->type() == QEvent::Wheel) {
        return scrollEvent(static_cast<QWheelEvent*>(event));
    }
    // Refresh pixels after a screen or DPR change without changing logical
    // geometry.
    if (event->type() == QEvent::ScreenChangeInternal
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        || event->type() == QEvent::DevicePixelRatioChange
#endif
    ) {
        m_qualityTimer.start();
    }
    return QWidget::event(event);
}

void PinWidget::updatePixmap()
{
    const auto aspectRatio =
      m_expanding ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio;
    const qreal iw = qMax<qreal>(1.0, m_pixmap.width());
    const qreal ih = qMax<qreal>(1.0, m_pixmap.height());
    // Zoom dimensions clamp to the virtual desktop (audit 9), mirroring
    // construction's desktop clamp: maximumWidth() is effectively
    // unbounded (its default is QWIDGETSIZE_MAX), so wheel zoom could
    // drive the settled smooth-scale to the 16384 px cap -- a ~600 MB
    // pixmap on the UI thread. The desktop size is the same bound the
    // constructor already enforces.
    const QSize desktopSize = desktopUnionSize();
    const qreal desktopW =
      desktopSize.isEmpty() ? qreal(MAX_PIN_DIMENSION) : desktopSize.width();
    const qreal desktopH =
      desktopSize.isEmpty() ? qreal(MAX_PIN_DIMENSION) : desktopSize.height();
    const qreal maxW =
      qMin<qreal>(qMin(iw * MAX_SCALE_FACTOR, MAX_PIN_DIMENSION), desktopW);
    const qreal maxH =
      qMin<qreal>(qMin(ih * MAX_SCALE_FACTOR, MAX_PIN_DIMENSION), desktopH);
    // Keep the window's own cap as a hard ceiling too.
    const qreal cappedW = qMin(maxW, qreal(maximumWidth()));
    const qreal cappedH = qMin(maxH, qreal(maximumHeight()));
    const qreal nw =
      qBound(MIN_SIZE, iw * m_currentStepScaleFactor * m_scaleFactor, cappedW);
    const qreal nh =
      qBound(MIN_SIZE, ih * m_currentStepScaleFactor * m_scaleFactor, cappedH);

    const QSize scaledSize = m_pixmap.size().scaled(nw, nh, aspectRatio);
    // Audit: on Windows/Unix discrete wheels report NoScrollPhase, which
    // takes the accumulate branch in scrollEvent(), so the commit branch
    // there never folds the step into m_scaleFactor. The accumulated step
    // then vanished when a pinch reset it to 1.0 and the pin visibly
    // jumped back. Fold it here instead: the size above already used
    // step*scaleFactor, so folding afterwards keeps the same product,
    // and a later pinch sees step == 1.0 with the zoom in scaleFactor.
    // (On macOS ScrollEnd folds first; this is then a multiply by 1.0.)
    // Review D6: clamp the folded state to the same desktop bound the
    // display size just took, so aggressive wheel/pinch zoom stops at
    // the ceiling instead of parking m_scaleFactor past it (dead
    // zoom-out for many notches). The bounds here mirror cappedW/H.
    {
        const qreal folded =
          qMax<qreal>(0.001, m_scaleFactor * m_currentStepScaleFactor);
        const qreal maxFold = qMin(cappedW / iw, cappedH / ih);
        const qreal minFold = qMin(MIN_SIZE / iw, MIN_SIZE / ih);
        m_scaleFactor =
          qBound(qMin(minFold, maxFold), folded, qMax(minFold, maxFold));
    }
    m_currentStepScaleFactor = 1.0;
    m_expanding = false;
    const QSize logicalSize =
      GeometryUtils::logicalSize(scaledSize, m_pixmap.devicePixelRatio());
    m_displaySize =
      QSize(qMax(1, logicalSize.width()), qMax(1, logicalSize.height()));
    renderPixmap(Qt::FastTransformation);
    adjustSize();
    m_qualityTimer.start();
}

void PinWidget::renderPixmap(Qt::TransformationMode mode)
{
    // Audit (review D1): every synchronous render installs newer pixels
    // than any in-flight pool smooth-scale, so invalidate pending
    // results here -- the single choke point updatePixmap, rotate (via
    // updatePixmap), the non-AA finishZoom path, and the ctor all pass
    // through. finishZoomAsync bumps again when it stamps its own
    // result, so its fresh result still applies.
    ++m_zoomGeneration;
    // Scale the full-resolution source directly to the window's physical
    // pixels. Retaining the source DPR here would make QLabel resample the
    // result again.
    const qreal dpr = m_label->devicePixelRatioF();
    QPixmap pix =
      m_pixmap.scaled(m_displaySize * dpr, Qt::IgnoreAspectRatio, mode);
    pix.setDevicePixelRatio(dpr);
    m_label->setPixmap(pix);
}

void PinWidget::finishZoom()
{
    if (m_updateTimer.isActive()) {
        return;
    }
    if (!m_antialiasingPinZoom) {
        renderPixmap(Qt::FastTransformation);
        return;
    }
    finishZoomAsync();
}

void PinWidget::finishZoomAsync()
{
    // Audit: the settled smooth scale ran synchronously on the GUI
    // thread over the full-resolution source (up to the desktop/16384
    // cap) -- a visible hitch after every wheel zoom. Convert once
    // here (GUI thread, QPixmap contract), smooth-scale on the pool,
    // and install the result guarded by generation + label liveness.
    ++m_zoomGeneration;
    const int generation = m_zoomGeneration;
    const qreal dpr = m_label->devicePixelRatioF();
    const QSize target = m_displaySize * dpr;
    if (target.isEmpty()) {
        return;
    }
    const QImage source = m_pixmap.toImage();
    if (source.isNull()) {
        return;
    }
    auto future = QtConcurrent::run([source, target]() {
        return source.scaled(
          target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    });
    // Stamp the generation the finished-handler checks: a result from
    // a superseded settle must not overwrite the newer fast render.
    m_zoomWatcher.setProperty("pinGeneration", generation);
    m_zoomWatcher.setFuture(future);
}

void PinWidget::pinchTriggered(QPinchGesture* gesture)
{
    bool scheduleUpdate = false;
    if (gesture->state() == Qt::GestureStarted) {
        m_currentStepScaleFactor = 1.0;
    }
    // scaleFactor() is the change since the previous event; totalScaleFactor()
    // grows monotonically on zoom-in and cannot represent a direction change
    // mid-gesture (zoom-out after zoom-in).
    if (gesture->changeFlags() & QPinchGesture::ScaleFactorChanged) {
        const qreal step = gesture->scaleFactor();
        if (step > 0.0 && !qFuzzyCompare(step, 1.0)) {
            const qreal iw = qMax<qreal>(1.0, m_pixmap.width());
            const qreal ih = qMax<qreal>(1.0, m_pixmap.height());
            const qreal minScale = qMin(MIN_SIZE / iw, MIN_SIZE / ih);
            // Review D6: desktop bound mirrors updatePixmap() -- pinch
            // state must not park past the display ceiling either.
            const QSize desktopSize = desktopUnionSize();
            const qreal desktopW = desktopSize.isEmpty()
                                     ? qreal(MAX_PIN_DIMENSION)
                                     : desktopSize.width();
            const qreal desktopH = desktopSize.isEmpty()
                                     ? qreal(MAX_PIN_DIMENSION)
                                     : desktopSize.height();
            const qreal maxScale =
              qMin<qreal>(MAX_SCALE_FACTOR,
                          qMin<qreal>(MAX_PIN_DIMENSION / iw,
                                      qMin<qreal>(MAX_PIN_DIMENSION / ih,
                                                  qMin<qreal>(desktopW / iw,
                                                              desktopH / ih))));
            m_scaleFactor = qBound(qMin(minScale, maxScale),
                                   m_scaleFactor * step,
                                   qMax(minScale, maxScale));
            m_expanding = step > 1.0;
            scheduleUpdate = true;
        }
    }
    if (gesture->state() == Qt::GestureFinished ||
        gesture->state() == Qt::GestureCanceled) {
        m_expanding = false;
    }
    if (scheduleUpdate) {
        m_qualityTimer.stop();
        m_updateTimer.start();
    }
}

void PinWidget::showContextMenu(const QPoint& pos)
{
    QMenu contextMenu(tr("Context menu"), this);

    QAction copyToClipboardAction(tr("Copy to clipboard"), this);
    connect(&copyToClipboardAction,
            &QAction::triggered,
            this,
            &PinWidget::copyToClipboard);
    contextMenu.addAction(&copyToClipboardAction);

    QAction saveToFileAction(tr("Save to file"), this);
    connect(
      &saveToFileAction, &QAction::triggered, this, &PinWidget::saveToFile);
    contextMenu.addAction(&saveToFileAction);

    QAction editAction(tr("Edit Pin"), this);
    connect(&editAction, &QAction::triggered, this, &PinWidget::edit);
    contextMenu.addAction(&editAction);

    contextMenu.addSeparator();

    QAction rotateRightAction(tr("Rotate Right"), this);
    connect(
      &rotateRightAction, &QAction::triggered, this, &PinWidget::rotateRight);
    contextMenu.addAction(&rotateRightAction);

    QAction rotateLeftAction(tr("Rotate Left"), this);
    connect(
      &rotateLeftAction, &QAction::triggered, this, &PinWidget::rotateLeft);
    contextMenu.addAction(&rotateLeftAction);

    QAction increaseOpacityAction(tr("Increase Opacity"), this);
    connect(&increaseOpacityAction,
            &QAction::triggered,
            this,
            &PinWidget::increaseOpacity);
    contextMenu.addAction(&increaseOpacityAction);

    QAction decreaseOpacityAction(tr("Decrease Opacity"), this);
    connect(&decreaseOpacityAction,
            &QAction::triggered,
            this,
            &PinWidget::decreaseOpacity);
    contextMenu.addAction(&decreaseOpacityAction);

    contextMenu.addSeparator();

    QAction shadowAction(tr("Drop shadow"), this);
    shadowAction.setCheckable(true);
    shadowAction.setChecked(m_shadowEffect->isEnabled());
    connect(
      &shadowAction, &QAction::toggled, this, &PinWidget::setShadowEnabled);
    contextMenu.addAction(&shadowAction);

    QAction closePinAction(tr("Close"), this);
    connect(&closePinAction, &QAction::triggered, this, &PinWidget::closePin);
    contextMenu.addSeparator();
    contextMenu.addAction(&closePinAction);

    contextMenu.exec(mapToGlobal(pos));
}

void PinWidget::copyToClipboard()
{
    // saveToClipboard already logs every failure path; logging the
    // result again here would duplicate the error notification (D10).
    saveToClipboard(m_pixmap);
}
void PinWidget::saveToFile()
{
    hide();
    saveToFilesystemGUI(m_pixmap);
    show();
}

void PinWidget::edit()
{
    QTimer::singleShot(0, this, [this]() { FlameshotDaemon::editPin(*this); });
}
