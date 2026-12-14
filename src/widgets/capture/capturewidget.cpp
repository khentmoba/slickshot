// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// Based on Lightscreen areadialog.cpp, Copyright 2017  Christian Kaiser
// <info@ckaiser.com.ar> released under the GNU GPL2
// <https://www.gnu.org/licenses/gpl-2.0.txt>

// Based on KDE's KSnapshot regiongrabber.cpp, revision 796531, Copyright 2007
// Luca Gugelmann <lucag@student.ethz.ch> released under the GNU LGPL
// <http://www.gnu.org/licenses/old-licenses/library.txt>

#include "capturewidget.h"
#include "config/cacheutils.h"
#include "config/generalconf.h"
#include "core/flameshot.h"
#include "core/qguiappcurrentscreen.h"
#include "tools/copy/copytool.h"
#include "tools/marker/markertool.h"
#include "utils/abstractlogger.h"
#include "utils/geometryutils.h"
#include "utils/screengrabber.h"
#include "utils/screenshotsaver.h"
#include "utils/windowpicker.h"
#include "widgets/capture/colorpicker.h"
#include "widgets/capture/hovereventfilter.h"
#include "widgets/capture/modificationcommand.h"
#include "widgets/capture/notifierbox.h"
#include "widgets/capture/overlaymessage.h"
#include "widgets/draggablewidgetmaker.h"
#include "widgets/orientablepushbutton.h"
#include "widgets/panel/sidepanelwidget.h"
#include "widgets/panel/utilitypanel.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFontMetrics>
#include <QLineEdit>
#include <QMessageBox>
#include <QPaintEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QTextEdit>
#include <QWindow>
#include <cmath>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>
#endif

#if !defined(DISABLE_UPDATE_CHECKER)
#include "widgets/updatenotificationwidget.h"
#endif

#define MOUSE_DISTANCE_TO_START_MOVING 3

auto const MOUSE_WHEEL_TRESHOLD = 60;

// CaptureWidget is the main component used to capture the screen. It contains
// an area of selection with its respective buttons.

// enableSaveWindow

CaptureWidget::CaptureWidget(const CaptureRequest& req,
                             bool fullScreen,
                             QWidget* parent)
  : QWidget(parent)
  , m_toolSizeByKeyboard(0)
  , m_mouseIsClicked(false)
  , m_captureDone(false)
  , m_previewEnabled(true)
  , m_adjustmentButtonPressed(false)
  , m_configError(false)
  , m_configErrorResolved(false)
#if !defined(DISABLE_UPDATE_CHECKER)
  , m_updateNotificationWidget(nullptr)
#endif
  , m_lastMouseWheel(0)
  , m_activeButton(nullptr)
  , m_activeTool(nullptr)
  , m_activeToolIsMoved(false)
  , m_toolWidget(nullptr)
  , m_panel(nullptr)
  , m_sidePanel(nullptr)
  , m_colorPicker(nullptr)
  , m_selection(nullptr)
  , m_magnifier(nullptr)
  , m_xywhDisplay(false)
  , m_xywhMetrics(font())
  , m_existingObjectIsChanged(false)
  , m_startMove(false)
  , m_showCrosshairLines(m_config.showCrosshairLines())
  , m_clipboardWorkaroundDone(false)

{
    // Qt treats setUndoLimit(0) as "no limit". The validator accepts 0
    // (and hand-edited/imported configs can carry it) while the UI never
    // offers it; each undo command holds two full tool-list copies, so
    // unlimited would leave annotation-session memory unbounded. Map 0
    // to the documented default of 100.
    const int undoLimit = m_config.undoLimit();
    m_undoStack.setUndoLimit(undoLimit > 0 ? undoLimit : 100);
    m_context.circleCount = 1;

    // Base config of the widget
    m_eventFilter = new HoverEventFilter(this);
    connect(m_eventFilter,
            &HoverEventFilter::hoverIn,
            this,
            &CaptureWidget::childEnter);
    connect(m_eventFilter,
            &HoverEventFilter::hoverOut,
            this,
            &CaptureWidget::childLeave);
    connect(&m_xywhTimer, &QTimer::timeout, this, &CaptureWidget::xywhTick);
    // else xywhTick keeps triggering when not needed
    m_xywhTimer.setSingleShot(true);
    m_persistTimer.setSingleShot(true);
    m_persistTimer.setInterval(400);
    connect(&m_persistTimer,
            &QTimer::timeout,
            this,
            &CaptureWidget::flushPersistToolSettings);
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::StrongFocus);
    m_opacity = m_config.contrastOpacity();
    m_uiColor = m_config.uiColor();
    m_contrastUiColor = m_config.contrastUiColor();
    // Snapshot these once: the activation path already validated the config
    // and the file watcher updates the error state; reading them on every
    // mouse move / paint is needless work.
    m_showSelectionGeometry = m_config.showSelectionGeometry();
    m_showSelectionGeometryHideTime = m_config.showSelectionGeometryHideTime();
    m_copyOnDoubleClick = m_config.copyOnDoubleClick();
    setMouseTracking(true);
    initContext(fullScreen, req);

    ScreenGrabber grabber;
    QScreen* selectedScreen = nullptr;

#if (defined(Q_OS_WIN) || defined(Q_OS_MACOS))
    // Top left of the whole set of screens
    QPoint topLeft(0, 0);
#endif
    if (fullScreen) {
        bool ok = true;
        int preSelectedMonitor;
        if (req.hasSelectedMonitor()) {
            preSelectedMonitor = req.selectedMonitor();
        } else {
            preSelectedMonitor = -1;
        }
        m_context.screenshot =
          grabber.grabEntireDesktop(ok, preSelectedMonitor);
        if (!ok) {
            // Error already logged in ScreenGrabber. Do not close() here:
            // WA_DeleteOnClose destroys the widget inside close(), and the
            // caller (Flameshot::gui) still reads isCaptureValid() on the
            // returned pointer. Let the caller own and delete it.
            m_captureFailed = true;
            return;
        }
        m_context.origScreenshot = m_context.screenshot;

        selectedScreen = grabber.getSelectedScreen();
        // Audit (B1): remember the grabbed screen on EVERY platform. The
        // member used to be assigned only in the Linux branch below, which
        // left it null on Windows/macOS: the screenRemoved / ScreenChange
        // cancel guard compared against a null QPointer and never fired,
        // so unplugging the captured monitor (or changing its scale)
        // mid-capture exported from the frozen, stale-scale screenshot.
        // (The Linux fallback below re-syncs the member when it resolves
        // a null here to the primary screen -- audit D1 on master.)
        m_selectedScreen = selectedScreen;

#if defined(Q_OS_WIN)
#if !defined(FLAMESHOT_DEBUG_CAPTURE)
        setWindowFlags(Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint |
                       Qt::Tool // Hides the taskbar icon
        );
#endif
        // Position the window at the selected screen's position
        // (or the topLeft of all screens if no specific screen was selected)
        if (selectedScreen) {
            move(selectedScreen->geometry().topLeft());
        } else {
            for (QScreen* const screen : QGuiApplication::screens()) {
                QPoint topLeftScreen = screen->geometry().topLeft();

                if (topLeftScreen.x() < topLeft.x()) {
                    topLeft.setX(topLeftScreen.x());
                }
                if (topLeftScreen.y() < topLeft.y()) {
                    topLeft.setY(topLeftScreen.y());
                }
            }
            move(topLeft);
        }
        // On Windows, account for DPR when sizing the window without truncating
        // fractional logical dimensions on 125%/150%/175% displays.
        QSize windowSize = selectedScreen
                             ? selectedScreen->geometry().size()
                             : GeometryUtils::logicalSize(
                                 pixmap().size(), pixmap().devicePixelRatio());
        resize(windowSize);

        if (selectedScreen != nullptr && windowHandle()) {
            windowHandle()->setScreen(selectedScreen);
        }
#elif defined(Q_OS_MACOS)
        if (!m_config.useNativeFullscreen()) {
            setWindowFlags(Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint |
                           Qt::Tool);
        }
        QScreen* currentScreen = QGuiAppCurrentScreen().currentScreen();
        if (currentScreen == nullptr) {
            currentScreen = QGuiApplication::primaryScreen();
        }
        if (currentScreen != nullptr) {
            move(currentScreen->geometry().x(), currentScreen->geometry().y());
            resize(currentScreen->size());
        }
// LINUX
#else
// Call cmake with -DFLAMESHOT_DEBUG_CAPTURE=ON to enable easier debugging
#if !defined(FLAMESHOT_DEBUG_CAPTURE)
        if (DesktopInfo().waylandDetected()) {
            setWindowFlags(Qt::BypassWindowManagerHint |
                           Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint |
                           Qt::Tool);
        } else {
            // Note: Qt::BypassWindowManagerHint is removed to fix x11 gnome
            // crash. It's needed on Cosmic
            setWindowFlags(Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint |
                           Qt::Tool);
        }
#endif

        // Always display on the selected screen (not spanning entire desktop)
        if (selectedScreen == nullptr) {
            selectedScreen = QGuiApplication::primaryScreen();
            // Audit (D1): the fallback above resolves only the local.
            // Single-monitor Linux returns from selectMonitorAndCrop()
            // without setting m_selectedMonitor, so getSelectedScreen()
            // is null with a successful grab; re-sync the member here or
            // the screen-change guard stays inert on that path (an
            // assignment right after the grab would capture the null).
            m_selectedScreen = selectedScreen;
        }
        if (selectedScreen != nullptr) {
            QRect screenGeom = selectedScreen->geometry();
            move(screenGeom.topLeft());
            resize(screenGeom.size());

            if (windowHandle()) {
                windowHandle()->setScreen(selectedScreen);
            }
        }
#endif
    }

    QVector<QRect> areas;
    if (m_context.fullscreen) {
        // Always display on a single screen, normalized to (0, 0)
        QScreen* screenForAreas = selectedScreen;
        if (!screenForAreas) {
            screenForAreas = QGuiAppCurrentScreen().currentScreen();
        }
        if (!screenForAreas) {
            screenForAreas = QGuiApplication::primaryScreen();
        }
        QRect r = screenForAreas ? screenForAreas->geometry() : QRect();
        r.moveTo(0, 0);
        areas.append(r);
    } else {
        areas.append(rect());
    }

    m_buttonHandler = new ButtonHandler(this);
    m_buttonHandler->updateScreenRegions(areas);
    m_buttonHandler->hide();

    initButtons();
    initSelection(); // button handler must be initialized before
    initShortcuts(); // must be called after initSelection
    // init magnify
    if (m_config.showMagnifier()) {
        // Live pointer: the loupe must sample the current composite (with
        // annotations drawn), not the clean plate from construction time.
        m_magnifier = new MagnifierWidget(
          &m_context.screenshot, m_uiColor, m_config.squareMagnifier(), this);
    }

    // Init color picker
    m_colorPicker = new ColorPicker(this);
    // Init notification widget
    m_notifierBox = new NotifierBox(this);
    initPanel();

    // TODO: Make it more clear why this has moved. In Qt6 some timing related
    // to constructors / connect signals has changed so if initPanel is called
    // after the connect a SEGFAULT occurs
    connect(m_colorPicker,
            &ColorPicker::colorSelected,
            this,
            [this](const QColor& c) {
                m_context.mousePos = mapFromGlobal(QCursor::pos());
                setDrawColor(c);
            });
    m_colorPicker->hide();

    // Init tool size sigslots
    connect(this,
            &CaptureWidget::toolSizeChanged,
            this,
            &CaptureWidget::onToolSizeChanged);

    m_notifierBox->hide();
    connect(m_notifierBox, &NotifierBox::hidden, this, [this]() {
        // Show cursor if it was hidden while adjusting tool size
        updateCursor();
        m_toolSizeByKeyboard = 0;
        onToolSizeChanged(m_context.toolSize);
    });

    // Flameshot::resolveAnyConfigErrors() already validated on the activation
    // path and the config file watcher revalidates on change, so running the
    // checks again here is redundant. Mirror the current state and keep the
    // (constant) error message cached instead.
    m_configError = m_config.hasError();
    m_configErrorMsg = m_config.errorMessage();
    connect(
      ConfigHandler::getInstance(), &ConfigHandler::error, this, [=, this]() {
          m_configError = true;
          m_configErrorResolved = false;
          // instance() is null before OverlayMessage::init() below and
          // after its widget is gone; every other caller null-checks.
          if (auto* overlay = OverlayMessage::instance()) {
              overlay->update();
          }
      });
    connect(ConfigHandler::getInstance(),
            &ConfigHandler::errorResolved,
            this,
            [=, this]() {
                m_configError = false;
                m_configErrorResolved = true;
                if (auto* overlay = OverlayMessage::instance()) {
                    overlay->update();
                }
            });

    // OverlayMessage is a child widget, so use widget-local coordinates
    // In fullscreen mode, use the normalized area; otherwise use widget rect
    QRect overlayArea =
      m_context.fullscreen && !areas.isEmpty() ? areas.first() : rect();
    OverlayMessage::init(this, overlayArea);

    if (m_config.showHelp()) {
        initHelpMessage();
        OverlayMessage::push(m_helpMessage);
    }

    // The quit prompt is created lazily in promptQuit(); most captures never
    // need it.

    updateCursor();
    // Live-screen guard: if the captured monitor is unplugged or its
    // devicePixelRatio changes while this overlay is open, the frozen
    // screenshot/geometry below would export at a stale scale. Cancel
    // instead (see handleScreenChanged).
    connect(
      qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen* removed) {
          // Review D4: only our captured screen's removal cancels;
          // an unplugged secondary monitor must not abort a capture
          // on the primary. m_selectedScreen is a QPointer, so a
          // null/dead pointer never matches the removed argument.
          if (removed == m_selectedScreen) {
              handleScreenChanged();
          }
      });
    m_exportPollTimer.setInterval(8);
    m_exportPollTimer.setSingleShot(true);
    connect(&m_exportPollTimer,
            &QTimer::timeout,
            this,
            &CaptureWidget::pollPendingEffects);
}

CaptureWidget::~CaptureWidget()
{
    // Audit: invalidate the eyedropper/magnifier raw pixmap pointers now,
    // while m_context is still alive. QObject children (the side panel and
    // its grabber, the magnifier) are destroyed from the base-class
    // destructor AFTER these members, so their app-wide event filters could
    // otherwise dereference a freed screenshot.
    if (!m_teardownInvalidated) {
        m_teardownInvalidated = true;
        if (m_sidePanel) {
            m_sidePanel->invalidateGrabberPixmap();
        }
        if (m_magnifier) {
            m_magnifier->setScreenshotPtr(nullptr);
        }
    }
    // Flush any debounced tool size/color so a capture completed right
    // after adjusting them still persists the values.
    flushPersistToolSettings();
#if defined(Q_OS_MACOS)
    for (QWidget* widget : qApp->topLevelWidgets()) {
        QString className(widget->metaObject()->className());
        if (0 ==
            className.compare(CaptureWidget::staticMetaObject.className())) {
            widget->showNormal();
            widget->hide();
            break;
        }
    }
#endif
    // Audit R6/D14 (+ audit F7): the happy path exports in closeEvent()
    // (above the GNOME workaround), while the widget is fully alive. The
    // destructor NEVER exports: a SAVE-without-path task would open a
    // modal QFileDialog::exec() re-entrantly from the destructor (the R6
    // case). All accept paths route through closeEvent(); this fallback
    // only keeps the last-region bookkeeping and warns.
    if (m_clipboardWorkaroundFailed) {
        // Audit (D2): the GNOME workaround's encode failed (immediate
        // null refusal or the compositor's lazy PNG fetch). Report the
        // failure instead of the success the workaround-suppressed
        // branch below would otherwise claim.
        emit Flameshot::instance()->captureFailed();
    } else if (m_captureDone && !m_captureExported &&
               !m_clipboardWorkaroundDone) {
        // Never run the full export from the destructor: a SAVE-without-path
        // task would open a modal QFileDialog::exec() re-entrantly while
        // this widget is being torn down (the R6 hazard). But a completed
        // COPY task must not be silently dropped either -- write the
        // clipboard non-modally (writeCaptureToClipboard is a plain
        // setPixmap, safe here) and warn. pixmap() is still safe: members
        // are alive at this point of the destructor body.
        const QRect selection =
          m_selection
            ? m_selection->geometry().translated(m_context.widgetOffset)
            : m_context.selection;
        if (m_selection) {
            setLastRegion(selection);
        }
        if (m_context.request.tasks() & CaptureRequest::COPY) {
            // Review D7: use only the already-composed screenshot -- no
            // flushPendingEffects() (waitForFinished blocks teardown) and
            // no pixmap() recompose/paint on a dying widget.
            // selectedScreenshotArea() is a plain crop of the composed
            // m_context.screenshot, safe here. A still-pending effect is
            // dropped with the warning (the composed pixels are the
            // placeholder-free last frame the user saw).
            const QPixmap done = m_context.selectedScreenshotArea();
            if (!done.isNull() && !writeCaptureToClipboard(done)) {
                qWarning() << "CaptureWidget: capture finished without "
                              "closeEvent; clipboard fallback write failed.";
            } else {
                qWarning() << "CaptureWidget: capture finished without "
                              "closeEvent; written to clipboard only "
                              "(full export skipped to avoid a modal dialog).";
            }
        } else {
            qWarning() << "CaptureWidget: capture finished without closeEvent; "
                          "export skipped (would open a modal dialog from the "
                          "destructor).";
        }
        m_captureExported = true;
    } else if (!m_captureDone) {
        // Optionally keep the region the user had selected even though the
        // capture was dismissed. This makes repeated captures with the same
        // area much faster without changing the default behaviour.
        if (m_config.saveLastRegion() && m_config.saveLastRegionOnCancel() &&
            m_selection != nullptr) {
            const QRect selection =
              m_selection->geometry().translated(m_context.widgetOffset);
            bool coversScreen = false;
            if (m_config.ignoreWholeScreenLastRegion()) {
                for (const QScreen* screen : QGuiApplication::screens()) {
                    if (selection.contains(
                          screen->geometry().adjusted(1, 1, -1, -1))) {
                        coversScreen = true;
                        break;
                    }
                }
            }
            if (!selection.isEmpty() && !coversScreen) {
                setLastRegion(selection);
            }
        }
        if (!m_captureFailed) {
            emit Flameshot::instance()->captureFailed();
        }
    }
}

void CaptureWidget::initButtons()
{
    auto allButtonTypes = CaptureToolButton::getIterableButtonTypes();
    auto visibleButtonTypes = m_config.buttons();
    if ((m_context.request.tasks() == CaptureRequest::NO_TASK) ||
        (m_context.request.tasks() == CaptureRequest::PRINT_GEOMETRY)) {
        allButtonTypes.removeOne(CaptureTool::TYPE_ACCEPT);
        visibleButtonTypes.removeOne(CaptureTool::TYPE_ACCEPT);
    } else {
        // Remove irrelevant buttons from both lists
        for (auto* buttonList : { &allButtonTypes, &visibleButtonTypes }) {
            buttonList->removeOne(CaptureTool::TYPE_SAVE);
            buttonList->removeOne(CaptureTool::TYPE_COPY);
#ifdef ENABLE_IMGUR
            buttonList->removeOne(CaptureTool::TYPE_IMAGEUPLOADER);
#endif
            buttonList->removeOne(CaptureTool::TYPE_OPEN_APP);
            buttonList->removeOne(CaptureTool::TYPE_PIN);
        }
    }
    QVector<CaptureToolButton*> vectorButtons;

    // Add all buttons but hide those that were disabled in the Interface config
    // This will allow keyboard shortcuts for those buttons to work
    for (CaptureTool::Type t : allButtonTypes) {
        auto* b = new CaptureToolButton(t, this, &m_config);
        if (!b->tool()) {
            // Review D2: a null-tool button (factory has no case for this
            // platform/type) must be fully inert -- skipping here keeps it
            // out of the shortcut bindings, click handlers, visible-button
            // list and m_tools, so setState()/initHelpMessage() can never
            // dereference it. The button still exists (hidden) so layout
            // bookkeeping that iterates children stays valid.
            b->hide();
            continue;
        }
        b->setColor(m_uiColor);
        b->hide();
        // CaptureToolButton tolerates a null tool (factory miss), but
        // CaptureWidget dereferences it unconditionally. Skip BEFORE any
        // shortcut wiring (the shortcut lambda calls setState(b)) so a
        // configured shortcut for a missing tool can never reach it.
        if (b->tool() == nullptr) {
            continue;
        }
        // must be enabled for SelectionWidget's eventFilter to work correctly
        b->setAttribute(Qt::WA_NoMousePropagation);
        makeChild(b);

        switch (t) {
            case CaptureTool::TYPE_UNDO:
            case CaptureTool::TYPE_REDO:
                // nothing to do, just skip non-dynamic buttons with existing
                // hard coded slots
                break;
            default:
                // Set shortcuts for a tool
                QString shortcut =
                  m_config.shortcut(QVariant::fromValue(t).toString());
                if (!shortcut.isEmpty()) {
                    auto shortcuts = newShortcut(shortcut, this, nullptr);
                    for (auto* sc : shortcuts) {
                        connect(sc, &QShortcut::activated, this, [=, this]() {
                            // Size keys set the size directly so they never
                            // commit a shape that is still being drawn.
                            if (t == CaptureTool::TYPE_SIZEINCREASE) {
                                setToolSize(m_context.toolSize + 1);
                            } else if (t == CaptureTool::TYPE_SIZEDECREASE) {
                                setToolSize(m_context.toolSize - 1);
                            } else {
                                setState(b);
                            }
                        });
                    }
                }
                break;
        }

        m_tools[t] = b->tool();
        m_toolButtons[t] = b;

        connect(b->tool(),
                &CaptureTool::requestAction,
                this,
                &CaptureWidget::handleToolSignal);

        if (visibleButtonTypes.contains(t)) {
            connect(b,
                    &CaptureToolButton::pressedButtonLeftClick,
                    this,
                    &CaptureWidget::handleButtonLeftClick);

            if (b->tool()->isSelectable()) {
                connect(b,
                        &CaptureToolButton::pressedButtonRightClick,
                        this,
                        &CaptureWidget::handleButtonRightClick);
            }

            vectorButtons << b;
        }
    }
    m_buttonHandler->setButtons(vectorButtons);
}

void CaptureWidget::handleButtonRightClick(CaptureToolButton* b)
{
    if (!b) {
        return;
    }

    // Guard: setState() below may destroy this widget via a tool's
    // pressed() -> REQ_CLOSE_GUI; the QPointer reads null afterwards.
    const QPointer<CaptureWidget> self(this);
    // if button already selected, do not deselect it on right click
    if (!m_activeButton || m_activeButton != b) {
        setState(b);
        if (self.isNull()) {
            return;
        }
    }
    if (!m_panel->isVisible()) {
        m_panel->show();
    }
}

void CaptureWidget::handleButtonLeftClick(CaptureToolButton* b)
{
    if (!b) {
        return;
    }
    setState(b);
}

QRect CaptureWidget::xywhRepaintRect() const
{
    if (!m_selection) {
        return rect();
    }
    // Expansion around the selection covering the readout box: the box
    // is drawn at the selection's corners/center, so union the painted
    // trail with the box the current selection would produce now (font
    // metrics included -- exact at any text scaling, no fixed margin
    // guess). Still far cheaper than repainting the whole desktop.
    const QRect selection = m_selection->geometry().normalized();
    // Audit (P3): reuse the cached metrics instead of constructing a
    // QFontMetrics on every geometry change during a drag.
    return selection.united(m_xywhPaintedRect)
      .united(xywhBoxRectForSelection(m_context.screenshot.devicePixelRatio(),
                                      m_xywhMetrics))
      .intersected(rect());
}

void CaptureWidget::xywhTick()
{
    if (captureFailed()) {
        return;
    }
    m_xywhDisplay = false;
    if (!m_xywhBoxRect.isEmpty()) {
        // Repaint the union of every box painted since the last tick:
        // intermediate boxes may sit partly outside the final one (and
        // outside the geometryChanged margin), so last-box-only would
        // leave ghost fragments behind (D4).
        update(m_xywhPaintedRect.intersected(rect()));
        m_xywhBoxRect = QRect();
        m_xywhPaintedRect = QRect();
    } else {
        update(xywhRepaintRect());
    }
}

void CaptureWidget::onDisplayGridChanged(bool display)
{
    m_displayGrid = display;
    if (!display) {
        m_gridTileCache.clear();
    }
    // The grid is drawn from a global lattice origin snapped to the
    // selection's top-left, so dots can bleed up to m_gridSize-1 px outside
    // the selection. Grow the invalidation by at least that (plus the 32 px
    // handle margin) or a dot just outside the margin ghosts after
    // toggle-off. The spinbox fires continuously while dragging, so a
    // blanket update() here would blit the full screenshot per tick.
    if (m_selection && !m_selection->geometry().isEmpty()) {
        const int margin = qMax(32, m_gridSize);
        update(
          (m_selection->geometry().adjusted(-margin, -margin, margin, margin))
            .intersected(rect()));
    } else {
        update();
    }
}

void CaptureWidget::onGridSizeChanged(int size)
{
    // drawGrid() takes integer modulo by m_gridSize and snapToGrid()
    // divides by it; 0 would crash / produce inf. Clamp at the setter
    // (the spinbox range alone is not a guard).
    const int oldGridSize = m_gridSize;
    m_gridSize = qBound(1, size, 1000);
    if (m_selection && !m_selection->geometry().isEmpty()) {
        // Cover both lattices: dots painted under the OLD size bleed up to
        // old-1 px outside, so a shrink needs the larger of the two.
        const int margin = qMax(qMax(32, oldGridSize), m_gridSize);
        update(
          (m_selection->geometry().adjusted(-margin, -margin, margin, margin))
            .intersected(rect()));
    } else {
        update();
    }
}

void CaptureWidget::startColorGrab()
{
    if (m_sidePanel) {
        m_sidePanel->startColorGrab();
    }
}

QRect CaptureWidget::xywhBoxRectForSelection(qreal scale,
                                             const QFontMetrics& fm) const
{
    if (!m_selection) {
        return QRect();
    }
    const QRect& selection = m_selection->geometry().normalized();
    // Audit: the readout is global coordinates; widget-local geometry must
    // first be translated by the widget offset (wrong on monitors left of /
    // above the primary, where the offset is negative).
    const QString xy =
      QString("%1x%2+%3+%4")
        .arg(QString::number(qRound(selection.width() * scale)),
             QString::number(qRound(selection.height() * scale)),
             QString::number(
               qRound((selection.left() + m_context.widgetOffset.x()) * scale)),
             QString::number(
               qRound((selection.top() + m_context.widgetOffset.y()) * scale)));
    QRect xybox = fm.boundingRect(xy);
    xybox.adjust(0, 0, 10, 12);
    int x0;
    int y0;
    switch (static_cast<GeneralConf::xywh_position>(m_showSelectionGeometry)) {
        case GeneralConf::xywh_top_left:
            x0 = selection.left();
            y0 = selection.top();
            break;
        case GeneralConf::xywh_bottom_left:
            x0 = selection.left();
            y0 = selection.bottom() - xybox.height();
            break;
        case GeneralConf::xywh_top_right:
            x0 = selection.right() - xybox.width();
            y0 = selection.top();
            break;
        case GeneralConf::xywh_bottom_right:
            x0 = selection.right() - xybox.width();
            y0 = selection.bottom() - xybox.height();
            break;
        case GeneralConf::xywh_center:
        default:
            x0 = selection.left() + (selection.width() - xybox.width()) / 2;
            y0 = selection.top() + (selection.height() - xybox.height()) / 2;
    }
    return QRect(x0, y0, xybox.width(), xybox.height());
}

void CaptureWidget::showxywh()
{
    if (captureFailed()) {
        return;
    }
    m_xywhDisplay = true;
    // Repaint only the region the box can occupy: the selection changed and
    // the readout position derives from it. The previous box is retained in
    // m_xywhPaintedRect and xywhTick repaints its union, so clearing it here
    // covers the whole trail without a full-widget blit on every drag move.
    // D6: also union the prospective box -- on tiny selections the box can
    // extend outside the selection rect (same position switch paintEvent
    // uses), and those overflow pixels must be repainted now, not only when
    // a later tick discovers them in m_xywhPaintedRect.
    // Audit D5: when m_selection is null the fallback m_context.selection is
    // already physical pixmap coordinates, so the widget offset must not be
    // added (it would double-transform). The widget-local branch translates
    // by the offset to present global coordinates.
    const bool hasWidgetSelection = m_selection != nullptr;
    const QRect selection = hasWidgetSelection
                              ? m_selection->geometry().normalized()
                              : m_context.selection;
    QRect area = m_xywhPaintedRect.united(selection);
    {
        const qreal scale = m_context.screenshot.devicePixelRatio();
        const QPoint originOffset =
          hasWidgetSelection ? m_context.widgetOffset : QPoint();
        const QString xy =
          QString("%1x%2+%3+%4")
            .arg(QString::number(qRound(selection.width() * scale)),
                 QString::number(qRound(selection.height() * scale)),
                 QString::number(
                   qRound((selection.left() + originOffset.x()) * scale)),
                 QString::number(
                   qRound((selection.top() + originOffset.y()) * scale)));
        // Audit (P3): cached metrics refreshed in paintEvent.
        QRect xybox = m_xywhMetrics.boundingRect(xy);
        xybox.adjust(0, 0, 10, 12);
        int x0 = 0, y0 = 0;
        switch (
          static_cast<GeneralConf::xywh_position>(m_showSelectionGeometry)) {
            case GeneralConf::xywh_top_left:
                x0 = selection.left();
                y0 = selection.top();
                break;
            case GeneralConf::xywh_bottom_left:
                x0 = selection.left();
                y0 = selection.bottom() - xybox.height();
                break;
            case GeneralConf::xywh_top_right:
                x0 = selection.right() - xybox.width();
                y0 = selection.top();
                break;
            case GeneralConf::xywh_bottom_right:
                x0 = selection.right() - xybox.width();
                y0 = selection.bottom() - xybox.height();
                break;
            case GeneralConf::xywh_center:
            default:
                x0 = selection.left() + (selection.width() - xybox.width()) / 2;
                y0 =
                  selection.top() + (selection.height() - xybox.height()) / 2;
                break;
        }
        area |= QRect(x0, y0, xybox.width(), xybox.height());
    }
    update(area.intersected(rect()));
    const int timeout = qBound(0, m_showSelectionGeometryHideTime, 600000);
    if (timeout != 0) {
        m_xywhTimer.start(timeout);
    }
}

void CaptureWidget::initHelpMessage()
{
    QList<std::pair<QString, QString>> keyMap;
    keyMap << std::pair(tr("Mouse"), tr("Select screenshot area"));
    keyMap << std::pair(tr("Left Click"), tr("Select window under cursor"));
    using CT = CaptureTool;
    for (auto toolType :
         { CT::TYPE_ACCEPT, CT::TYPE_SAVE, CT::TYPE_COPY, CT::TYPE_PIN }) {
        if (!m_tools.contains(toolType)) {
            continue;
        }
        auto* tool = m_tools[toolType];
        if (tool == nullptr) {
            continue; // Review D2: null-tool entries must not dereference
        }
        QString shortcut =
          m_config.shortcut(QVariant::fromValue(toolType).toString());
        shortcut.replace("Return", "Enter");
        if (!shortcut.isEmpty()) {
            keyMap << std::pair(shortcut, tool->description());
        }
    }
    QString selectAllShortcut = m_config.shortcut("TYPE_SELECT_ALL");
    if (!selectAllShortcut.isEmpty()) {
        keyMap << std::pair(selectAllShortcut, tr("Select entire screen"));
    }
    keyMap << std::pair(tr("Mouse Wheel"), tr("Change tool size"));
    keyMap << std::pair(tr("Right Click"), tr("Show color picker"));
    keyMap << std::pair(m_config.shortcut("TYPE_TOGGLE_PANEL"),
                        tr("Open side panel"));
    keyMap << std::pair(tr("Esc"), tr("Exit"));

    m_helpMessage = OverlayMessage::compileFromKeyMap(keyMap);
}

void CaptureWidget::flushPendingEffects()
{
    bool flushedAny = false;
    for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
        if (toolItem.isNull()) {
            continue;
        }
        if (toolItem->flushPending()) {
            flushedAny = true;
        }
    }
    if (flushedAny) {
        // Non-bumping recompose: the flushed effect installed the live
        // generation, so this paint must not advance it (D1 loop). Only
        // when something actually flushed -- a no-pending export keeps the
        // already-composed screenshot untouched.
        drawToolsData(true, QRect(), false);
    }
}

QPixmap CaptureWidget::pixmap()
{
    flushPendingEffects();
    return m_context.selectedScreenshotArea();
}

bool CaptureWidget::hasPendingEffects() const
{
    for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
        if (!toolItem.isNull() && toolItem->hasPendingCompute()) {
            return true;
        }
    }
    return false;
}

void CaptureWidget::handleScreenChanged()
{
    if (captureFailed() || m_captureDone || !isVisible()) {
        return;
    }
    // Cancel rather than export from a stale geometry/DPR: the frozen
    // screenshot was grabbed at the old scale, so a continued drag would
    // produce a clipped/wrongly-scaled result with no error. Closing
    // without m_captureDone routes through the destructor's captureFailed
    // emit, same as Esc.
    qWarning() << "CaptureWidget: screen removed or scale changed during "
                  "capture; cancelling capture.";
    close();
}

// Finish whatever the current tool is doing, if there is a current active
// tool.
bool CaptureWidget::commitCurrentTool()
{
    if (captureFailed()) {
        return false;
    }
    if (m_activeTool) {
        if (m_activeTool->isValid() && !m_activeTool->editMode()) {
            // Push every finished shape onto the object stack so it survives
            // the next drawToolsData() recompose. Baking widget-less tools
            // straight into the screenshot lost them on recompose. Tools with
            // an editor widget behave the same as before.
            pushToolToStack();
        } else {
            processPixmapWithTool(&m_context.screenshot, m_activeTool);
            // The bake diverged the live screenshot from the clean
            // composite: invalidate the seed so the next recompose takes
            // the full path instead of trusting stale bounds/pixels.
            m_composedScreenshot = QPixmap();
            m_composedScreenshotKey = 0;
            m_cleanCompositeKey = 0;
            m_composedBounds = QRect();
            m_lastSelectionRect = QRect();
        }
        if (m_toolWidget) {
            m_toolWidget->update();
        }
        releaseActiveTool();
        return true;
    }
    return false;
}

void CaptureWidget::initQuitPrompt()
{
    m_quitPrompt = new QMessageBox;
    makeChild(m_quitPrompt);

    QString baseSheet = "QDialog { background-color: %1; }"
                        "QLabel, QCheckBox { color: %2 }"
                        "QPushButton { background-color: %1; color: %2 }";
    QColor text = ColorUtils::colorIsDark(m_uiColor) ? Qt::white : Qt::black;
    QString styleSheet = baseSheet.arg(m_uiColor.name(), text.name());

    m_quitPrompt->setStyleSheet(styleSheet);
    m_quitPrompt->setWindowTitle(tr("Quit Capture"));
    m_quitPrompt->setText(tr("Are you sure you want to quit capture?"));
    m_quitPrompt->setIcon(QMessageBox::Icon::Question);
    m_quitPrompt->setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    m_quitPrompt->setDefaultButton(QMessageBox::No);

    auto* check = new QCheckBox(tr("Do not show this again"));
    m_quitPrompt->setCheckBox(check);

    // Call show() first, otherwise the correct geometry cannot be fetched
    // for centering the window on the screen
    m_quitPrompt->show();
    QRect position = m_quitPrompt->frameGeometry();
    QScreen* currentScreen = QGuiAppCurrentScreen().currentScreen();
    if (currentScreen == nullptr) {
        currentScreen = QGuiApplication::primaryScreen();
    }
    if (currentScreen != nullptr) {
        // The prompt is a child of the capture widget, so move() takes
        // coordinates relative to it. The screen geometry is global, which only
        // matches when the capture widget starts at the global origin.
        position.moveCenter(
          mapFromGlobal(currentScreen->availableGeometry().center()));
        m_quitPrompt->move(position.topLeft());
    }
    m_quitPrompt->hide();

    QObject::connect(check, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setShowQuitPrompt(!checked);
    });
}

bool CaptureWidget::promptQuit()
{
    // Create and position the prompt only when it is actually needed.
    if (!m_quitPrompt) {
        initQuitPrompt();
    }
    return m_quitPrompt->exec() == QMessageBox::Yes;
}

void CaptureWidget::cancelPendingActionTool()
{
    if (!m_pendingActionTool.isNull()) {
        m_pendingActionTool = nullptr;
        m_exportPollTimer.stop();
    }
}

void CaptureWidget::deleteToolWidgetOrClose()
{
    if (captureFailed()) {
        return;
    }
    // Audit D12: Esc supersedes a deferred action-tool press on EVERY
    // branch (layer deselect / panel hide / tool-widget delete included),
    // not only the uncheck branch -- the deferred Copy must not fire
    // after the user pressed Esc.
    cancelPendingActionTool();
    if (m_activeButton != nullptr) {
        uncheckActiveTool();
    } else if (m_panel->activeLayerIndex() >= 0) {
        // remove active tool selection
        m_panel->setActiveLayer(-1);
    } else if (m_panel->isVisible()) {
        // hide panel if visible
        m_panel->hide();
    } else if (m_toolWidget) {
        // delete toolWidget if exists
        m_toolWidget->hide();
        delete m_toolWidget;
        m_toolWidget = nullptr;
        if (isVisible() && !isTextInputFocused()) {
            setFocus(Qt::OtherFocusReason);
        }
    } else if (m_colorPicker && m_colorPicker->isVisible()) {
        m_colorPicker->hide();
    } else {
        // close CaptureWidget
        if (m_config.showQuitPrompt()) {
            // need to show prompt (created lazily by promptQuit())
            if (promptQuit()) {
                close();
            }
        } else {
            close();
        }
    }
}

void CaptureWidget::releaseActiveTool()
{
    const bool hadToolWidget = !m_toolWidget.isNull();
    if (m_activeTool) {
        if (m_activeTool->editMode()) {
            // Object shouldn't be deleted here because it is in the undo/redo
            // stack, just set current pointer to null
            m_activeTool->setEditMode(false);
            if (m_activeTool->isChanged()) {
                pushObjectsStateToUndoStack();
            }
        } else {
            delete m_activeTool;
        }
        m_activeTool = nullptr;
    }
    if (m_toolWidget) {
        m_toolWidget->hide();
        delete m_toolWidget;
        m_toolWidget = nullptr;
    }
    if (hadToolWidget && isVisible() && !isTextInputFocused()) {
        setFocus(Qt::OtherFocusReason);
    }
}

void CaptureWidget::uncheckActiveTool()
{
    if (captureFailed()) {
        return;
    }
    // Audit D8/D12: an uncheck supersedes a deferred action-tool press.
    cancelPendingActionTool();
    // uncheck active tool
    m_panel->setToolWidget(nullptr);
    if (m_activeButton) {
        m_activeButton->setChecked(false);
    }
    updateTool(activeButtonTool());
    m_activeButton = nullptr;
    // updateTool(activeButtonTool()) above still saw the active button, so
    // it took the preview branch and never cleared the footprint. Clear it
    // now, while deactivating, instead of leaving the ghost until the next
    // mouse move.
    updateTool(nullptr);
    releaseActiveTool();
    updateSelectionState();
    updateCursor();
}

void CaptureWidget::pollPendingEffects()
{
    // Audit (D10): a GNOME lazy-encode failure can land while this poll
    // is already running -- the watcher's scheduled close is ignored
    // (m_exportInProgress), so the poll must honor the flag itself.
    // Exit without exporting: clear the in-progress state and close, so
    // the destructor is the sole terminal signal (captureFailed). The
    // close is accepted because m_exportInProgress is cleared first.
    if (m_clipboardWorkaroundFailed) {
        m_exportInProgress = false;
        m_exportPollTimer.stop();
        close();
        return;
    }
    // Audit (R2): bound the poll. Both effect computes are finite loops,
    // so an endless pending state means something wedged elsewhere
    // (thread-pool starvation, a stuck watcher); while polling, the
    // hidden widget plus m_pendingExportOwner make every later capture a
    // silent no-op. After the deadline, flush synchronously (the
    // computes are finite, so the flush terminates) instead of
    // suppressing captures forever.
    const bool expired =
      m_exportPollStart.isValid() && m_exportPollStart.elapsed() >= 30000;
    if (hasPendingEffects() && !expired) {
        m_exportPollTimer.start();
        return;
    }
    if (expired && hasPendingEffects() && !m_exportPollExpired) {
        m_exportPollExpired = true;
        qWarning() << "CaptureWidget: pending effects did not finish "
                      "within 30 s; flushing synchronously.";
    }
    flushPendingEffects();
    if (hasPendingEffects() && !expired) {
        m_exportPollTimer.start();
        return;
    }
    // Past the deadline a tool may still report pending even after its
    // flush: exporting what we have is better than never exporting, and
    // pixmap() below re-flushes as a belt-and-suspenders. In the normal
    // (non-expired) branch control reaches here only when nothing is
    // pending, so no placeholder can export.
    //
    // Audit D8/D12: a deferred action-tool press (setState poll) runs
    // here once the effects land -- including past the deadline, where
    // the widget stays visible and the flush above already waited.
    if (m_pendingActionTool) {
        // Audit: an action tool deferred its pressed() dispatch while
        // effects computed (see setState()). Run it now -- pressed()
        // snapshots the flushed screenshot and emits REQ_CAPTURE_DONE_OK
        // / REQ_CLOSE_GUI, which routes through closeEvent() exactly like
        // an immediate click. Guard with QPointer: pressed() may close
        // (and synchronously delete) this widget.
        CaptureTool* const actionTool = m_pendingActionTool;
        m_pendingActionTool = nullptr;
        m_exportInProgress = false;
        // Audit D8: mirror the immediate setState() path -- commit any
        // shape started during the wait first, so it is not left
        // uncommitted (and dropped) by the export close.
        commitCurrentTool();
        const QPointer<CaptureWidget> self(this);
        CaptureTool* const backupTool = m_activeTool;
        m_activeTool = actionTool;
        actionTool->pressed(m_context);
        if (self.isNull()) {
            return;
        }
        m_activeTool = backupTool;
        // Accept/Copy/Save/Pin/Open-App emit done+close from pressed(),
        // so closeEvent() already ran finishExport(). If nothing closed
        // us (a tool that only requested more state), fall back to the
        // normal export so the deferred click is never dropped.
        if (!m_captureExported && isVisible()) {
            finishExport(pixmap());
        }
        return;
    }
    finishExport(pixmap());
}

void CaptureWidget::finishExport(const QPixmap& capture)
{
    m_captureExported = true;
    m_exportInProgress = false;
    m_exportPollTimer.stop();
    const QRect selection =
      m_selection ? m_selection->geometry().translated(m_context.widgetOffset)
                  : m_context.selection;
    if (m_selection) {
        setLastRegion(selection);
    }
    // Dispatch through the async-PNG export: PNG-encoded tasks (raw
    // output, PNG-path save, save-after-copy) encode on the thread pool
    // (capture kept alive by value) and land back on this thread as
    // captureTaken/captureFailed, so no PNG encode blocks here. Non-PNG
    // tasks dispatch immediately. The widget stayed alive because it was
    // hidden (no close ran while m_exportInProgress deferred
    // destruction); close for real now -- a delivered close re-enters
    // closeEvent, but m_captureExported already guards a second export.
    // Review D3: when the encode is still running, Flameshot keeps this
    // widget alive (pending-capture ownership) and closes it from the
    // completion callback, so beginCapture is not released mid-export.
    // Audit (B3): the immediate branch of exportCaptureWithPngImpl()
    // already closes the owner, so this trailing close() double-closes.
    // WA_DeleteOnClose -> deleteLater makes that benign today, but a
    // synchronous deletion would turn it into a use-after-free; guard it
    // with the QPointer idiom used elsewhere in this file.
    const QPointer<CaptureWidget> self(this);
    Flameshot::instance()->exportCaptureWithPng(
      capture, {}, selection, m_context.request, this);
    if (self) {
        close();
    }
}

void CaptureWidget::closeEvent(QCloseEvent* event)
{
    if (captureFailed()) {
        QWidget::closeEvent(event);
        return;
    }
    // Async export deferral: the first close with a completed capture and
    // pending background effect work (pixelate/invert watcher) hides the
    // overlay and polls the watchers off the completion click instead of
    // blocking the GUI thread in waitForFinished(). While
    // m_exportInProgress the widget is hidden, so no further close is
    // delivered and WA_DeleteOnClose cannot delete it mid-poll;
    // finishExport() closes for real once the effects land. GNOME owns
    // its COPY close (below), so it must never defer: the workaround's
    // second pass expects the synchronous first-close contract.
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    bool gnomeOwnsCloseUpFront = false;
    if (m_context.request.tasks() & CaptureRequest::COPY) {
        DesktopInfo desktopInfo;
        gnomeOwnsCloseUpFront =
          desktopInfo.waylandDetected() &&
          desktopInfo.windowManager() == DesktopInfo::GNOME;
    }
#endif
    // Review D2/D10: a close delivered while an export is already
    // deferring (any path that closes this widget -- re-showed duplicate
    // hotkey, macOS reopen) must not fall through to a second
    // finishExport. Ignore it; the running poll finishes the one export.
    // (The widget is hidden mid-export, so a delivered close can only
    // come from those paths.)
    if (m_exportInProgress) {
        event->ignore();
        return;
    }
    // Audit (D2/D9): a failed GNOME lazy encode marks the flag and
    // schedules this close; after COPY is stripped gnomeOwnsCloseUpFront
    // reads false, so without this guard the close defers into the
    // effect poll, which exports anyway (captureTaken) before the
    // destructor emits captureFailed. A failed workaround must fall
    // through to the normal close -- the destructor is the sole
    // terminal signal (mirrors the export gate below).
    if (m_captureDone && !m_captureExported && hasPendingEffects() &&
        !m_clipboardWorkaroundFailed
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
        && !gnomeOwnsCloseUpFront
#endif
    ) {
        event->ignore();
        m_exportInProgress = true;
        // (Master armed m_exportPollStart below; the merged poll deadline
        // is master's 30 s flush. This branch's older fail-fast timer was
        // dropped in the merge -- see pollPendingEffects().)
        // Review D10: mark finishing BEFORE hiding, so a duplicate
        // hotkey during the effect poll sees the pending flag (set
        // earlier than the PNG encode's) and never re-shows this widget.
        Flameshot::instance()->markPendingExport(this);
        hide();
        // Poll each event-loop turn (8 ms) without blocking via the
        // widget-owned timer (review D1): no stack-captured callable
        // outlives this frame. flushPendingEffects() in the watcher
        // branch uses waitForFinished() as a no-op (already finished)
        // when the poll observes completion -- the block is a single
        // ready-check, never the full compute.
        m_exportPollStart.start();
        m_exportPollExpired = false;
        m_exportPollTimer.start();
        return;
    }
    // Audit R6/D4: export explicitly here, while the widget is fully
    // alive, instead of from ~CaptureWidget. The SAVE-without-path case
    // opens a modal save dialog; running that nested exec() from the
    // destructor made teardown re-entrant (nested event delivery could
    // paint/touch the dying widget) and could leave the process stuck
    // inside a destructor. The flag keeps the destructor to bookkeeping
    // only.
    //
    // On GNOME/Wayland the workaround below owns this close instead: it
    // ignores the close, strips COPY, and sets the clipboard itself.
    // Exporting here first would run every task (double save dialog /
    // double file, plus a clipboard set the workaround then repeats)
    // and set the flag, leaving the workaround's second pass to rely on
    // ordering luck. Detect that case up front and skip the export so
    // exactly one of the two paths exports.
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    // Audit (D2/D8): a failed GNOME lazy encode marks the failure flag
    // and schedules this second close. COPY is already stripped and
    // m_clipboardWorkaroundDone is true, so gnomeOwnsClose below reads
    // false -- without this gate the pass exports the remaining tasks
    // (captureTaken) and the destructor then also emits captureFailed.
    // Skip the export; the destructor is the sole terminal signal.
    if (m_captureDone && !m_captureExported && !m_clipboardWorkaroundFailed) {
        const bool copyRequested =
          (m_context.request.tasks() & CaptureRequest::COPY);
        bool gnomeOwnsClose = false;
        if (copyRequested && !m_clipboardWorkaroundDone) {
            DesktopInfo desktopInfo;
            gnomeOwnsClose = desktopInfo.waylandDetected() &&
                             desktopInfo.windowManager() == DesktopInfo::GNOME;
        }
        if (!gnomeOwnsClose) {
            // Audit D1: finishExport() may destroy this widget
            // synchronously (WA_DeleteOnClose inside the synchronous
            // dispatch close). Snapshot before, bail after -- never
            // touch a member (or `event`) once destroyed.
            const QPointer<CaptureWidget> self(this);
            finishExport(pixmap());
            if (self.isNull()) {
                return;
            }
        }
    }
#else
    if (m_captureDone && !m_captureExported && !m_clipboardWorkaroundFailed) {
        // Audit D1: finishExport() may destroy this widget
        // synchronously (WA_DeleteOnClose inside the synchronous
        // dispatch close). Snapshot before, bail after -- never touch
        // a member (or `event`) once destroyed.
        const QPointer<CaptureWidget> self(this);
        finishExport(pixmap());
        if (self.isNull()) {
            return;
        }
    }
#endif

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    /* GNOME copy problem workaround, copy
       operation seems to work only when there
       is a visible window to retrieve the
       data from. On GNOME, the GUI should
       handle the copy operation, not the
       daemon.
    */
    const bool copyRequested =
      (m_context.request.tasks() & CaptureRequest::COPY);

    if (m_captureDone && copyRequested) {
        DesktopInfo desktopInfo;
        const bool needGnomeWorkaround =
          desktopInfo.waylandDetected() &&
          desktopInfo.windowManager() == DesktopInfo::GNOME;

        if (needGnomeWorkaround && !m_clipboardWorkaroundDone) {
            event->ignore();
            m_clipboardWorkaroundDone = true;
            m_context.request.removeTask(CaptureRequest::COPY);
            AbstractLogger::info()
              << "GNOME Wayland detected; keeping capture window alive until "
                 "clipboard data is fetched.";
            // Audit (D2): consume the return. On failure (null pixmap)
            // nothing was installed -- no mime data, no hide, no 500 ms
            // safety timer -- so leaving the ignored-close state would
            // park a visible overlay only a second close could dismiss.
            // Accept the close instead; the failure flag makes the
            // destructor emit captureFailed.
            if (!saveToClipboardGnomeWorkaround(pixmap(), this)) {
                m_clipboardWorkaroundFailed = true;
                QWidget::closeEvent(event);
            }
            return;
        }
    }
#endif

    QWidget::closeEvent(event);
}

void CaptureWidget::paintEvent(QPaintEvent* paintEvent)
{
    if (captureFailed()) {
        return;
    }
    // Audit: the exposed region lets us skip the grid/tool-preview/crosshair
    // work when a paint touches a small strip. Qt clips the screenshot
    // blit and the xywh box anyway, so those stay as-is.
    const QRect exposed = paintEvent != nullptr ? paintEvent->rect() : rect();
    QPainter painter(this);
    if (!painter.isActive()) {
        return;
    }
    GeneralConf::xywh_position position =
      static_cast<GeneralConf::xywh_position>(m_showSelectionGeometry);
    /* QPainter::save and restore is somewhat costly so we try to guess
       if we need to do it here. What that means is that if you add
       anything to the paintEvent and want to save/restore you should
       add a test to the below if statement -- also if you change
       any of the conditions that current trigger it you'll need to change here,
       too
    */
    bool save = false;
    if (m_xywhDisplay ||                           // clause 1: xywh display
        m_displayGrid ||                           // clause 2: display grid
        (m_activeTool && m_mouseIsClicked) ||      // clause 3: tool/click
        (m_previewEnabled && activeButtonTool() && // clause 4: mouse preview
         m_activeButton->tool()->showMousePreview())) {
        painter.save();
        save = true;
    }
    painter.drawPixmap(0, 0, m_context.screenshot);
    // Audit D3: gate on the PROSPECTIVE box rect, not the cached one --
    // m_xywhBoxRect starts empty and is only assigned inside the gated
    // block, so the old predicate was always false and the readout could
    // never draw. xywhBoxRectForSelection() computes the box the current
    // selection would produce (font metrics included).
    // Audit (P3): one painter.fontMetrics() for the gate and the box
    // (was two constructions per paint), and refresh the cached metrics
    // showxywh() reads between paints.
    const QFontMetrics fm = painter.fontMetrics();
    m_xywhMetrics = fm;
    if (m_selection && m_xywhDisplay &&
        exposed.intersects(xywhBoxRectForSelection(
          m_context.screenshot.devicePixelRatio(), fm))) {
        const QRect& selection = m_selection->geometry().normalized();
        const qreal scale = m_context.screenshot.devicePixelRatio();
        QRect xybox;

        // Round like logicalToPixmap() does for the exported region, so the
        // readout matches the pixmap the user actually gets at fractional DPR.
        // Audit: translate by the widget offset first (global coordinates).
        QString xy =
          QString("%1x%2+%3+%4")
            .arg(QString::number(qRound(selection.width() * scale)),
                 QString::number(qRound(selection.height() * scale)),
                 QString::number(qRound(
                   (selection.left() + m_context.widgetOffset.x()) * scale)),
                 QString::number(qRound(
                   (selection.top() + m_context.widgetOffset.y()) * scale)));

        xybox = fm.boundingRect(xy);
        // the small numbers here are just margins so the text doesn't
        // smack right up to the box; they aren't critical and the box
        // size itself is tied to the font metrics
        xybox.adjust(0, 0, 10, 12);
        // in anticipation of making the position adjustable
        int x0, y0;
        // Move these to header

        switch (position) {
            case GeneralConf::xywh_top_left:
                x0 = selection.left();
                y0 = selection.top();
                break;
            case GeneralConf::xywh_bottom_left:
                x0 = selection.left();
                y0 = selection.bottom() - xybox.height();
                break;
            case GeneralConf::xywh_top_right:
                x0 = selection.right() - xybox.width();
                y0 = selection.top();
                break;
            case GeneralConf::xywh_bottom_right:
                x0 = selection.right() - xybox.width();
                y0 = selection.bottom() - xybox.height();
                break;
            case GeneralConf::xywh_center:
            default:
                x0 = selection.left() + (selection.width() - xybox.width()) / 2;
                y0 =
                  selection.top() + (selection.height() - xybox.height()) / 2;
        }

        QColor uicolor = m_uiColor;
        uicolor.setAlpha(200);
        // Record where the box lands so xywhTick can repaint just it (and
        // every box painted since, via the union in m_xywhPaintedRect).
        m_xywhBoxRect = QRect(x0, y0, xybox.width(), xybox.height());
        m_xywhPaintedRect |= m_xywhBoxRect;
        painter.fillRect(
          x0, y0, xybox.width(), xybox.height(), QBrush(uicolor));
        painter.setPen(ColorUtils::colorIsDark(uicolor) ? Qt::white
                                                        : Qt::black);
        painter.drawText(x0,
                         y0,
                         xybox.width(),
                         xybox.height(),
                         Qt::AlignVCenter | Qt::AlignHCenter,
                         xy);
    }

    if (m_displayGrid) {
        // Audit D3: the lattice origin snaps to the selection's top-left,
        // so dots bleed up to gridSize-1 px outside it (see
        // onDisplayGridChanged). Gate on the bleed-expanded selection.
        const QRect selectionRect =
          m_selection ? m_selection->geometry().normalized() : QRect();
        const int bleed = qMax(32, m_gridSize);
        const bool touchesGrid =
          selectionRect.isEmpty() || exposed.intersects(selectionRect.adjusted(
                                       -bleed, -bleed, bleed, bleed));
        if (touchesGrid) {
            drawGrid(painter);
        }
    }

    if (m_activeTool && m_mouseIsClicked) {
        m_activeTool->process(painter, m_context.screenshot);
    } else if (m_previewEnabled && activeButtonTool() &&
               m_activeButton->tool()->showMousePreview()) {
        m_activeButton->tool()->paintMousePreview(painter, m_context);
    }
    if (save)
        painter.restore();
    // draw inactive region
    drawInactiveRegion(&painter);

    if (m_showCrosshairLines && m_previewEnabled && !m_activeButton &&
        !m_activeTool && !m_crosshairPos.isNull()) {
        // Audit D3: the lines span the full widget width/height, so gate
        // on either strip intersecting the exposed region (an exposed
        // horizontal strip contains the horizontal line even when the
        // crosshair point itself is outside it).
        const bool horizontalVisible =
          exposed.top() <= m_crosshairPos.y() + 1 &&
          exposed.bottom() >= m_crosshairPos.y();
        const bool verticalVisible = exposed.left() <= m_crosshairPos.x() + 1 &&
                                     exposed.right() >= m_crosshairPos.x();
        if (horizontalVisible || verticalVisible) {
            drawCrosshairLines(painter);
        }
    }

    if (!isActiveWindow()) {
        drawErrorMessage(
          tr("SlickShot has lost focus. Keyboard shortcuts won't "
             "work until you click somewhere."),
          &painter);
    } else if (m_configError) {
        drawErrorMessage(m_configErrorMsg, &painter);
    } else if (m_configErrorResolved) {
        drawErrorMessage(tr("Configuration error resolved. Launch SlickShot "
                            "again to apply it."),
                         &painter);
    }
}

void CaptureWidget::showColorPicker(const QPoint& pos)
{
    // Try to select new object if current pos out of active object
    auto toolItem = activeToolObject();
    if (!toolItem || (toolItem && !toolItem->boundingRect().contains(pos))) {
        selectToolItemAtPos(pos);
    }

    // save current state for undo/redo stack
    if (m_panel->activeLayerIndex() >= 0) {
        m_captureToolObjectsBackup = m_captureToolObjects;
    }

    // Call color picker
    m_colorPicker->move(pos.x() - m_colorPicker->width() / 2,
                        pos.y() - m_colorPicker->height() / 2);
    m_colorPicker->raise();
    m_colorPicker->show();
}

bool CaptureWidget::startDrawObjectTool(const QPoint& pos)
{
    const CaptureTool::Type activeType = activeButtonToolType();
    if (activeType != CaptureTool::NONE &&
        activeType != CaptureTool::TYPE_MOVESELECTION &&
        activeType != CaptureTool::TYPE_SELECT) {
        // A click outside an open text editor both commits that text and
        // starts a new annotation. Returning false here used to swallow the
        // click, which made placing a second text need two clicks.
        commitCurrentTool();
        m_activeTool = m_activeButton->tool()->copy(this);

        connect(this,
                &CaptureWidget::colorChanged,
                m_activeTool,
                &CaptureTool::onColorChanged);
        connect(this,
                &CaptureWidget::toolSizeChanged,
                m_activeTool,
                &CaptureTool::onSizeChanged);
        connect(m_activeTool,
                &CaptureTool::requestAction,
                this,
                &CaptureWidget::handleToolSignal);

        m_context.mousePos = m_displayGrid ? snapToGrid(pos) : pos;
        m_activeTool->drawStart(m_context);

        // The panel config widget belongs to the prototype button tool, but
        // edits must reach the live copy now drawing. Install the copy's own
        // config widget only after drawStart() returns: drawStart emits
        // REQ_ADD_CHILD_WIDGET synchronously, which opens the text editor and
        // deletes any config widget created before it. Snapshot copies stay
        // frozen because copy() no longer cross-wires the source widget.
        if (m_panel && m_activeTool->type() == CaptureTool::TYPE_TEXT) {
            m_panel->setToolWidget(m_activeTool->configurationWidget());
        }

        return true;
    }
    return false;
}

void CaptureWidget::pushUndoStateForTest()
{
    // Same shape as a real commit: backup snapshot first, then the push
    // (which deep-copies the live list into the command).
    m_captureToolObjectsBackup = m_captureToolObjects;
    pushObjectsStateToUndoStack();
}

qint64 CaptureWidget::undoRetainedVolumeForTest() const
{
    qint64 total = 0;
    for (int i = 0; i < m_undoStack.count(); ++i) {
        const auto* command =
          dynamic_cast<const ModificationCommand*>(m_undoStack.command(i));
        if (command == nullptr) {
            continue;
        }
        total += command->retainedVolume();
    }
    return total;
}

void CaptureWidget::pushObjectsStateToUndoStack()
{
    // Snapshot the live list into the command by copy (the widget keeps
    // its working list), but MOVE the already-made backup snapshot in:
    // the old code passed both by const& and the command deep-copied
    // both again -- up to three full-list clones per commit. The backup
    // member is cleared by the move, so the explicit clear() is gone.
    CaptureToolObjects liveSnapshot;
    liveSnapshot = m_captureToolObjects;
    auto* command = new ModificationCommand(
      this, std::move(liveSnapshot), std::move(m_captureToolObjectsBackup));
    m_undoStack.push(command);

    // Retained-volume guard: each command holds two full snapshots, so
    // 100 commits of dense pencil strokes / pixelate effects could retain
    // hundreds of MB invisibly. The count limit stays user-visible; this
    // prunes the oldest commands only when the estimated retained volume
    // (ModificationCommand::retainedVolume(), 1 unit ~= 1 KiB) exceeds
    // the budget, keeping recent undo intact and bounding peak memory
    // within a capture.
    //
    // QUndoStack cannot drop individual commands (setUndoLimit() only
    // works on an empty stack, and command(i) is const with stack
    // ownership -- clear() would destroy the survivors too), so the
    // prune deep-copies the newest suffix into fresh commands, clears
    // the stack, and re-pushes them. Like every fresh command, the
    // survivors skip their first redo() on push (m_skipFirstRedo), which
    // is correct: their state is already applied. The just-pushed
    // command is always kept.
    constexpr qint64 kMaxUndoVolumeUnits = 256 * 1024; // ~256 MiB-ish units
    const auto retainedVolume = [this]() {
        qint64 total = 0;
        for (int i = 0; i < m_undoStack.count(); ++i) {
            if (const auto* cmd = dynamic_cast<const ModificationCommand*>(
                  m_undoStack.command(i))) {
                total += cmd->retainedVolume();
            }
        }
        return total;
    };
    if (retainedVolume() > kMaxUndoVolumeUnits && m_undoStack.count() > 1) {
        // Newest-first suffix whose volume fits the budget (always keep
        // at least the just-pushed command, even if it alone is huge).
        qint64 keptVolume = 0;
        int keepFrom = m_undoStack.count() - 1;
        for (int i = m_undoStack.count() - 1; i >= 0; --i) {
            const auto* cmd =
              dynamic_cast<const ModificationCommand*>(m_undoStack.command(i));
            const qint64 volume = cmd ? cmd->retainedVolume() : 0;
            if (i != m_undoStack.count() - 1 &&
                keptVolume + volume > kMaxUndoVolumeUnits) {
                break;
            }
            keptVolume += volume;
            keepFrom = i;
        }
        if (keepFrom > 0) {
            // Deep-copy the survivors (their states), clear the stack
            // (destroying the pruned oldest), then re-push fresh commands
            // whose first redo is already consumed.
            struct SurvivorState
            {
                CaptureToolObjects after;
                CaptureToolObjects before;
            };
            QVector<SurvivorState> survivors;
            survivors.reserve(m_undoStack.count() - keepFrom);
            for (int i = keepFrom; i < m_undoStack.count(); ++i) {
                const auto* cmd = dynamic_cast<const ModificationCommand*>(
                  m_undoStack.command(i));
                if (cmd == nullptr) {
                    continue;
                }
                survivors.append(SurvivorState{ cmd->afterStateCopy(),
                                                cmd->beforeStateCopy() });
            }
            const int oldIndex = m_undoStack.index();
            const int dropped = keepFrom;
            m_undoStack.clear();
            for (SurvivorState& survivor : survivors) {
                m_undoStack.push(new ModificationCommand(
                  this, std::move(survivor.after), std::move(survivor.before)));
            }
            // Restore the cursor relative to the surviving suffix.
            m_undoStack.setIndex(
              qBound(0, oldIndex - dropped, m_undoStack.count()));
        }
    }
}

int CaptureWidget::selectToolItemAtPos(const QPoint& pos)
{
    // Try to select existing tool, "-1" - no active tool
    int activeLayerIndex = -1;
    auto selectionMouseSide = m_selection->getMouseSide(pos);
    const bool canSelectObject =
      m_activeButton.isNull() ||
      activeButtonToolType() == CaptureTool::TYPE_SELECT;
    if (canSelectObject && m_captureToolObjects.size() > 0 &&
        (selectionMouseSide == SelectionWidget::NO_SIDE ||
         selectionMouseSide == SelectionWidget::CENTER)) {
        auto toolItem = activeToolObject();
        if (!toolItem || !toolItem->boundingRect().contains(pos)) {
            activeLayerIndex = m_captureToolObjects.find(pos, size());
            int oldToolSize = m_context.toolSize;
            m_panel->setActiveLayer(activeLayerIndex);
            drawObjectSelection();
            if (oldToolSize != m_context.toolSize) {
                emit toolSizeChanged(m_context.toolSize);
            }
        }
    }
    return activeLayerIndex;
}

void CaptureWidget::mousePressEvent(QMouseEvent* e)
{
    if (captureFailed()) {
        return;
    }
#if defined(Q_OS_WIN)
    activateCaptureWindow();
#endif
    m_startMove = false;
    m_startMovePos = QPoint();
    m_mousePressedPos = e->pos();
    invalidateDragBase();
    m_activeToolOffsetToMouseOnStart = QPoint();
    if (m_colorPicker->isVisible()) {
        updateCursor(e->pos());
        return;
    }
    // reset object selection if capture area selection is active
    if (m_selection->getMouseSide(e->pos()) != SelectionWidget::CENTER) {
        m_panel->setActiveLayer(-1);
    }
    if (e->button() == Qt::RightButton) {
        if (m_activeTool && m_activeTool->editMode()) {
            return;
        }
        showColorPicker(m_mousePressedPos);
        return;
    } else if (e->button() == Qt::LeftButton) {
        m_mouseIsClicked = true;

        // Click using a tool excluding tool MOVE and SELECT
        if (startDrawObjectTool(m_mousePressedPos)) {
            // return if success
            return;
        }
    }

    // Commit current tool if it has edit widget and mouse click is outside
    // of it
    if (m_toolWidget && !m_toolWidget->geometry().contains(e->pos())) {
        commitCurrentTool();
        m_panel->setToolWidget(nullptr);
        drawToolsData();
        updateLayersPanel();
    }

    selectToolItemAtPos(m_mousePressedPos);
    updateSelectionState();
    updateCursor(e->pos());
}

void CaptureWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (captureFailed()) {
        return;
    }
    int activeLayerIndex = m_panel->activeLayerIndex();
    if (activeLayerIndex != -1) {
        // Start object editing
        auto activeTool = m_captureToolObjects.at(activeLayerIndex);
        if (activeTool && activeTool->type() == CaptureTool::TYPE_TEXT) {
            // Refresh the layers panel before taking the edit pointer. The
            // refresh emits layerChanged, which makes updateActiveLayer push a
            // pending tool-size change to the undo stack. That redo deep-copies
            // the stored objects, so the editor must be attached to the fresh
            // object, not the one we read before the refresh.
            updateLayersPanel();
            m_activeTool = m_captureToolObjects.at(activeLayerIndex);
            if (m_activeTool.isNull() || m_activeTool->pos() == nullptr) {
                return;
            }
            m_mouseIsClicked = false;
            m_context.mousePos = *m_activeTool->pos();
            m_captureToolObjectsBackup = m_captureToolObjects;
            m_activeTool->setEditMode(true);
            drawToolsData();
            handleToolSignal(CaptureTool::REQ_ADD_CHILD_WIDGET);
            if (!m_activeTool.isNull()) {
                m_panel->setToolWidget(m_activeTool->configurationWidget());
            }
        }
    } else if (m_selection->geometry().contains(event->pos())) {
        if ((event->button() == Qt::LeftButton) && m_copyOnDoubleClick) {
            CopyTool copyTool;
            connect(&copyTool,
                    &CopyTool::requestAction,
                    this,
                    &CaptureWidget::handleToolSignal);
            copyTool.pressed(m_context);
            // Audit: pressed() synchronously closed this widget
            // (WA_DeleteOnClose). Pumping events here could run the delete
            // while this member function is still on the stack. Return
            // immediately; the export already happened in closeEvent().
            return;
        }
    }
}

void CaptureWidget::mouseMoveEvent(QMouseEvent* e)
{
    if (captureFailed()) {
        return;
    }
    if (m_magnifier) {
        if (!m_activeButton) {
            if (!m_magnifier->isVisible()) {
                m_magnifier->show();
            }
            updateMagnifierArea();
        } else if (m_magnifier->isVisible()) {
            m_magnifier->hide();
        }
    }

    m_context.mousePos = e->pos();
    if (m_showCrosshairLines) {
        updateCrosshairStrips(m_crosshairPos);
        m_crosshairPos = e->pos();
        updateCrosshairStrips(m_crosshairPos);
    }
    if (e->buttons() != Qt::LeftButton) {
        updateTool(activeButtonTool());
        updateCursor(e->pos());
        return;
    }

    // The rest assumes that left mouse button is clicked
    const bool canMoveExistingObject =
      m_activeButton.isNull() ||
      activeButtonToolType() == CaptureTool::TYPE_SELECT;
    if (canMoveExistingObject && !m_activeTool &&
        m_panel->activeLayerIndex() >= 0) {
        // Move existing object
        if (!m_startMove) {
            // Check for the minimal offset to start moving an object
            if (m_startMovePos.isNull()) {
                m_startMovePos = e->pos();
            }
            if ((e->pos() - m_startMovePos).manhattanLength() >
                MOUSE_DISTANCE_TO_START_MOVING) {
                m_startMove = true;
            }
        }
        if (m_startMove) {
            QPointer<CaptureTool> activeTool =
              m_captureToolObjects.at(m_panel->activeLayerIndex());
            if (activeTool.isNull() || activeTool->pos() == nullptr) {
                m_startMove = false;
                return;
            }
            if (m_activeToolOffsetToMouseOnStart.isNull()) {
                setCursor(Qt::ClosedHandCursor);
                m_activeToolOffsetToMouseOnStart =
                  e->pos() - *activeTool->pos();
            }
            if (!m_activeToolIsMoved) {
                // save state before movement for undo stack
                m_captureToolObjectsBackup = m_captureToolObjects;
            }
            m_activeToolIsMoved = true;
            // update the old region of the selection, margins are added to
            // ensure selection outline is updated too
            update(paddedUpdateRect(activeTool->boundingRect()));
            activeTool->move(e->pos() - m_activeToolOffsetToMouseOnStart);
            // Content changed: effect tools above this layer must recompute.
            m_captureToolObjects.touchLayer(m_panel->activeLayerIndex());
            redrawFromLayer(m_panel->activeLayerIndex());
        }
    } else if (m_activeTool) {
        // drawing with a tool
        if (m_adjustmentButtonPressed) {
            m_activeTool->drawMoveWithAdjustment(e->pos());
        } else {
            m_activeTool->drawMove(m_displayGrid ? snapToGrid(e->pos())
                                                 : e->pos());
        }
        // update drawing object
        updateTool(m_activeTool);
        // Hides the buttons under the mouse. If the mouse leaves, it shows
        // them.
        if (m_buttonHandler->buttonsAreInside()) {
            const bool containsMouse =
              m_buttonHandler->contains(m_context.mousePos);
            if (containsMouse) {
                m_buttonHandler->hide();
            } else if (m_selection->isVisible()) {
                m_buttonHandler->show();
            }
        }
    }
    updateCursor(e->pos());
}

void CaptureWidget::mouseReleaseEvent(QMouseEvent* e)
{
    if (captureFailed()) {
        return;
    }
    invalidateDragBase();

    // A click without a drag selects the window under the cursor.
    if (e->button() == Qt::LeftButton && !m_colorPicker->isVisible() &&
        !m_activeTool && !m_selection->isVisible() &&
        m_panel->activeLayerIndex() == -1 &&
        (e->pos() - m_mousePressedPos).manhattanLength() <=
          MOUSE_DISTANCE_TO_START_MOVING) {
        // Guard: selectWindowAt() emits geometrySettled, whose handler may
        // close this widget (ACCEPT_ON_SELECT); the QPointer reads null
        // afterwards and the tail must not touch freed children.
        const QPointer<CaptureWidget> self(this);
        selectWindowAt(e->pos());
        if (self.isNull()) {
            return;
        }
    }

    if (e->button() == Qt::LeftButton && m_colorPicker->isVisible()) {
        // Color picker
        if (m_colorPicker->isVisible() && m_panel->activeLayerIndex() >= 0 &&
            m_context.color.isValid()) {
            pushObjectsStateToUndoStack();
        }
        m_colorPicker->setNewColor();
        m_colorPicker->hide();
        if (!m_context.color.isValid()) {
            m_context.color = m_config.drawColor();
            m_panel->show();
        }
    } else if (m_mouseIsClicked) {
        if (m_activeTool) {
            // end draw/edit
            m_activeTool->drawEnd(m_context.mousePos);
            if (m_activeTool->isValid()) {
                pushToolToStack();
            } else if (!m_toolWidget) {
                releaseActiveTool();
            }
        } else {
            if (m_activeToolIsMoved) {
                m_activeToolIsMoved = false;
                pushObjectsStateToUndoStack();
            }
        }
    }
    m_mouseIsClicked = false;
    m_activeToolIsMoved = false;
    m_startMove = false;

    updateSelectionState();
    updateCursor(e->pos());
}

void CaptureWidget::selectWindowAt(const QPoint& pos)
{
    const QRect windowRect = WindowPicker::windowRectAt(mapToGlobal(pos));
    if (windowRect.isNull()) {
        return;
    }
    const QRect local =
      windowRect.translated(-mapToGlobal(QPoint(0, 0))).intersected(rect());
    if (local.width() < 2 || local.height() < 2) {
        return;
    }
    m_selection->setGeometry(local);
    m_selection->show();
    m_context.selection = extendedRect(local);
    // Guard: geometrySettled may close this widget (ACCEPT_ON_SELECT --
    // instant capture); the tail below must not run on freed memory.
    const QPointer<CaptureWidget> self(this);
    emit m_selection->geometrySettled();
    if (self.isNull()) {
        return;
    }
    updateSelectionState();
    updateCursor();
}

/**
 * Was updateThickness.
 * - Update tool mouse preview
 * - Show notifier box displaying the new thickness
 * - Update selected object thickness
 */
void CaptureWidget::setToolSize(int size)
{
    if (captureFailed()) {
        return;
    }
    int oldSize = m_context.toolSize;
    m_context.toolSize = qBound(1, size, maxToolSize);
    updateTool(activeButtonTool());

    QScreen* topLeftScreen = QGuiAppCurrentScreen().currentScreen();
    QPoint topLeft(0, 0);
    if (topLeftScreen) {
        topLeft = topLeftScreen->geometry().topLeft();
    } else {
        QScreen* primary = QGuiApplication::primaryScreen();
        if (primary) {
            topLeft = primary->geometry().topLeft();
        }
    }
    int offset = m_notifierBox->width() / 4;
    m_notifierBox->move(mapFromGlobal(topLeft) + QPoint(offset, offset));
    m_notifierBox->showMessage(QString::number(m_context.toolSize));

    if (m_context.toolSize != oldSize) {
        emit toolSizeChanged(m_context.toolSize);
    }
}

void CaptureWidget::keyPressEvent(QKeyEvent* e)
{
    if (captureFailed()) {
        return;
    }
    // Audit: digits typed into the text tool / side-panel editors must not
    // resize the active tool (typing "200" would set size 200). NOTE: while
    // an editor owns focus the capture widget receives no key events at all,
    // so this guard only fires when focus is inside the capture hierarchy;
    // the shortcut filter (tagShortcut/eventFilter) covers the editor case.
    if (isTextInputFocused()) {
        m_toolSizeByKeyboard = 0;
        return;
    }
    // If the key is a digit, change the tool size
    bool ok;
    int digit = e->text().toInt(&ok);
    if (ok && ((e->modifiers() == Qt::NoModifier) ||
               e->modifiers() == Qt::KeypadModifier)) { // digit received
        m_toolSizeByKeyboard = 10 * m_toolSizeByKeyboard + digit;
        setToolSize(m_toolSizeByKeyboard);
        if (m_context.toolSize != m_toolSizeByKeyboard) {
            // The tool size was out of range and was clipped by setToolSize
            m_toolSizeByKeyboard = 0;
        }
    } else {
        m_toolSizeByKeyboard = 0;
    }

    if (!m_selection->isVisible()) {
        return;
    } else if (e->key() == Qt::Key_Control) {
        m_adjustmentButtonPressed = true;
        updateCursor();
    }
}

void CaptureWidget::keyReleaseEvent(QKeyEvent* e)
{
    if (captureFailed()) {
        return;
    }
    if (e->key() == Qt::Key_Control) {
        m_adjustmentButtonPressed = false;
        updateCursor();
    }
}

void CaptureWidget::wheelEvent(QWheelEvent* e)
{
    if (captureFailed()) {
        return;
    }
    /* Mouse scroll usually gives value 120, not more or less, just how many
     * times.
     * Touchpad gives the value 2 or more (usually 2-8), it doesn't give
     * too big values like mouse wheel on normal scrolling, so it is almost
     * impossible to scroll. It's easier to calculate number of requests and do
     * not accept events faster that one in 200ms.
     * */
    int toolSizeOffset = 0;
    if (qAbs(e->angleDelta().y()) >= MOUSE_WHEEL_TRESHOLD) {
        auto const delta =
          qMax(qMin(e->angleDelta().y() / MOUSE_WHEEL_TRESHOLD, 1), -1);
        if (activeButtonTool() &&
            activeButtonTool()->handleMouseWheelEvent(
              delta, m_adjustmentButtonPressed, m_context)) {
            // The wheel handler only changed tool state (e.g. the circle
            // counter number, drawn by paintMousePreview); repaint just the
            // preview footprint instead of the whole desktop per tick.
            updateTool(activeButtonTool());
            return;
        }
        toolSizeOffset = delta;
    } else {
        // touchpad scroll
        qint64 current = QDateTime::currentMSecsSinceEpoch();
        if ((current - m_lastMouseWheel) > 200) {
            if (e->angleDelta().y() > 0) {
                toolSizeOffset = 1;
            } else if (e->angleDelta().y() < 0) {
                toolSizeOffset = -1;
            }
            m_lastMouseWheel = current;
        } else {
            return;
        }
    }

    setToolSize(m_context.toolSize + toolSizeOffset);
}

void CaptureWidget::leaveEvent(QEvent* event)
{
    if (captureFailed()) {
        QWidget::leaveEvent(event);
        return;
    }
    if (m_showCrosshairLines && !m_crosshairPos.isNull()) {
        updateCrosshairStrips(m_crosshairPos);
        m_crosshairPos = QPoint();
    }
    QWidget::leaveEvent(event);
}

void CaptureWidget::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (captureFailed()) {
        return;
    }
    m_context.widgetOffset = mapToGlobal(QPoint(0, 0));
    if (!m_context.fullscreen) {
        m_panel->setFixedHeight(height());
        m_buttonHandler->updateScreenRegions(rect());
    }
    // The magnifier is a fixed-size child with no layout, so a parent
    // resize does not resize it on its own; follow explicitly or the loupe
    // stays clipped to its construction size after a DPI/window change.
    if (m_magnifier) {
        m_magnifier->setFixedSize(size());
    }
}

void CaptureWidget::moveEvent(QMoveEvent* e)
{
    QWidget::moveEvent(e);
    m_context.widgetOffset = mapToGlobal(QPoint(0, 0));
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // If a compositor moved the window to the wrong screen, move it back.
    // Audit (P2): attempt the correction once, deferred -- on Wayland the
    // compositor owns placement and may never honor the request, so the
    // old unconditional re-move fought it on every configure event for
    // the whole capture (and risked synchronous re-entrancy on X11).
    if (!m_positionCorrectionTried && m_context.fullscreen &&
        m_selectedScreen &&
        geometry().topLeft() != m_selectedScreen->geometry().topLeft()) {
        m_positionCorrectionTried = true;
        const QPointer<QScreen> screen = m_selectedScreen;
        QTimer::singleShot(0, this, [this, screen]() {
            if (!screen.isNull() && isVisible() &&
                geometry().topLeft() != screen->geometry().topLeft()) {
                move(screen->geometry().topLeft());
            }
        });
    }
#endif
}

void CaptureWidget::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (captureFailed()) {
        return;
    }
    // Preset-selection settle re-emit: initSelection() emits
    // geometrySettled synchronously during construction, before show. If
    // Qt reports the selection as not-visible-to then (the common
    // pre-show case) the handler hides the button handler and the
    // ACCEPT_ON_SELECT branch never runs -- --region/-s hangs in the
    // overlay and the toolbar never appears. Re-emit once now that the
    // widget is shown so both fire correctly. Guarded by QPointer: the
    // handler may close (ACCEPT_ON_SELECT -> WA_DeleteOnClose); nothing
    // after it may touch freed members.
    if (m_pendingPresetSettle) {
        m_pendingPresetSettle = false;
        const QPointer<CaptureWidget> self(this);
        if (m_selection && m_selection->isVisible()) {
            emit m_selection->geometrySettled();
        }
        if (self.isNull()) {
            return;
        }
    }
#if defined(Q_OS_WIN)
    if (!e->spontaneous() && m_context.fullscreen) {
        activateCaptureWindow();
        HWND hwnd = reinterpret_cast<HWND>(winId());
        if (hwnd && GetForegroundWindow() != hwnd) {
            QTimer::singleShot(25, this, [this]() {
                if (isVisible()) {
                    activateCaptureWindow();
                }
            });
        }
    }
#endif
}

void CaptureWidget::changeEvent(QEvent* e)
{
    if (captureFailed()) {
        QWidget::changeEvent(e);
        return;
    }
    if (e->type() == QEvent::ActivationChange) {
        QPoint bottomRight = rect().bottomRight();
        // Update the message in the bottom right corner. A rough estimate is
        // used for the update rect
        update(QRect(bottomRight - QPoint(1000, 200), bottomRight));
    }
    if (e->type() == QEvent::ScreenChangeInternal
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        || e->type() == QEvent::DevicePixelRatioChange
#endif
    ) {
        // Review D4: only cancel when the change touches OUR captured
        // screen -- the screen now holding this widget (ScreenChangeInternal
        // / DPR change are delivered to the widget that moved screens).
        // A change on another monitor never reaches this widget, and a
        // drag onto a differently scaled screen lands here with the OLD
        // screenshot, which is exactly the stale-scale case to cancel.
        if (screen() == m_selectedScreen) {
            handleScreenChanged();
        }
    }
}

void CaptureWidget::initContext(bool fullscreen, const CaptureRequest& req)
{
    m_context.color = m_config.toolColor(activeButtonToolType());
    m_context.widgetOffset = mapToGlobal(QPoint(0, 0));
    m_context.mousePos = mapFromGlobal(QCursor::pos());
    m_context.toolSize = m_config.toolSize(CaptureTool::NONE);
    m_context.fullscreen = fullscreen;

    // initialize m_context.request
    m_context.request = req;
}

void CaptureWidget::initPanel()
{
    // Use widget-local coordinates (rect()) for all child widgets
    // Child widgets use parent-relative coordinate system, not global screen
    // coords
    QRect panelRect = rect();

    if (m_config.showSidePanelButton()) {
        auto* panelToggleButton =
          new OrientablePushButton(tr("Tool Settings"), this);
        makeChild(panelToggleButton);
        panelToggleButton->setColor(m_uiColor);
        panelToggleButton->setOrientation(
          OrientablePushButton::VerticalBottomToTop);
#if defined(Q_OS_MACOS)
        panelToggleButton->move(
          0,
          static_cast<int>(panelRect.height() / 2) -
            static_cast<int>(panelToggleButton->width() / 2));
#else
        // panelRect is already adjusted for DPR, so centering calculations work
        // correctly
        panelToggleButton->move(panelRect.x(),
                                panelRect.y() + panelRect.height() / 2 -
                                  panelToggleButton->width() / 2);
#endif
        panelToggleButton->setCursor(Qt::ArrowCursor);
        (new DraggableWidgetMaker(this))->makeDraggable(panelToggleButton);
        connect(panelToggleButton,
                &QPushButton::clicked,
                this,
                &CaptureWidget::togglePanel);
    }

    m_panel = new UtilityPanel(this);
    m_panel->hide();
    makeChild(m_panel);
#if defined(Q_OS_MACOS)
    m_panel->setFixedWidth(static_cast<int>(m_colorPicker->width() * 1.5));
    m_panel->setFixedHeight(height());
#else
    // Panel uses widget-local coordinates (parent-relative)
    panelRect.setWidth(m_colorPicker->width() * 1.5);
    m_panel->setGeometry(panelRect);
#endif
    connect(m_panel,
            &UtilityPanel::layerChanged,
            this,
            &CaptureWidget::updateActiveLayer);
    connect(m_panel,
            &UtilityPanel::moveUpClicked,
            this,
            &CaptureWidget::onMoveCaptureToolUp);
    connect(m_panel,
            &UtilityPanel::moveDownClicked,
            this,
            &CaptureWidget::onMoveCaptureToolDown);

    m_sidePanel = new SidePanelWidget(&m_context.screenshot, this);
    connect(m_sidePanel,
            &SidePanelWidget::colorChanged,
            this,
            &CaptureWidget::setDrawColor);
    connect(m_sidePanel,
            &SidePanelWidget::toolSizeChanged,
            this,
            &CaptureWidget::onToolSizeChanged);
    connect(this,
            &CaptureWidget::colorChanged,
            m_sidePanel,
            &SidePanelWidget::onColorChanged);
    connect(this,
            &CaptureWidget::toolSizeChanged,
            m_sidePanel,
            &SidePanelWidget::onToolSizeChanged);
    connect(m_sidePanel,
            &SidePanelWidget::togglePanel,
            m_panel,
            &UtilityPanel::toggle);
    connect(
      m_sidePanel, &SidePanelWidget::showPanel, m_panel, &UtilityPanel::show);
    connect(
      m_sidePanel, &SidePanelWidget::hidePanel, m_panel, &UtilityPanel::hide);
    connect(m_sidePanel,
            &SidePanelWidget::displayGridChanged,
            this,
            &CaptureWidget::onDisplayGridChanged);
    connect(m_sidePanel,
            &SidePanelWidget::gridSizeChanged,
            this,
            &CaptureWidget::onGridSizeChanged);
    // TODO replace with a CaptureWidget signal
    emit m_sidePanel->colorChanged(m_context.color);
    emit toolSizeChanged(m_context.toolSize);
    m_panel->pushWidget(m_sidePanel);

    // Fill undo/redo/history list widget
    m_panel->fillCaptureTools(m_captureToolObjects.captureToolObjects());
}

#if !defined(DISABLE_UPDATE_CHECKER)
void CaptureWidget::showAppUpdateNotification(const AppUpdateInfo& info)
{
    if (captureFailed()) {
        return;
    }
    if (!m_config.checkForUpdates()) {
        // option check for updates disabled
        return;
    }
    if (nullptr == m_updateNotificationWidget) {
        m_updateNotificationWidget = new UpdateNotificationWidget(this, info);
        makeChild(m_updateNotificationWidget);
    } else {
        m_updateNotificationWidget->setUpdateInfo(info);
    }
    const int ax = qMax(0, (width() - m_updateNotificationWidget->width()) / 2);
    m_updateNotificationWidget->move(ax, 0);
    m_updateNotificationWidget->show();
}
#endif

void CaptureWidget::initSelection()
{
    // Be mindful of the order of statements, so that slots are called properly
    m_selection = new SelectionWidget(m_uiColor, this);
    QRect initialSelection = m_context.request.initialSelection();
    connect(m_selection, &SelectionWidget::geometryChanged, this, [this]() {
        // The selection border is painted by SelectionWidget, but the dimmed
        // strips belong to this widget's paintEvent. The child only repaints
        // its own border region, so repaint the union of the previous and
        // new selection here or the old dim shape ghosts during a drag.
        const QRect previousSelection = m_context.selection;
        QRect constrainedToCaptureArea =
          m_selection->geometry().intersected(rect());
        m_context.selection = extendedRect(constrainedToCaptureArea);

        // Generous margin around the union: covers selection handles and
        // their antialiased edges without repainting the whole desktop.
        const int margin = 32;
        update((previousSelection | m_context.selection)
                 .adjusted(-margin, -margin, margin, margin)
                 .intersected(rect()));
        m_buttonHandler->hide();
        updateCursor();
        updateSizeIndicator();
        OverlayMessage::pop();
    });
    connect(m_selection, &SelectionWidget::geometrySettled, this, [this]() {
        // Guard: the ACCEPT_ON_SELECT branch below closes (and, via
        // WA_DeleteOnClose, destroys) this widget; the QPointer reads null
        // afterwards so the tail returns before touching freed children.
        const QPointer<CaptureWidget> self(this);
        if (m_selection->isVisibleTo(this)) {
            auto& req = m_context.request;
            if (req.tasks() & CaptureRequest::ACCEPT_ON_SELECT) {
                req.removeTask(CaptureRequest::ACCEPT_ON_SELECT);
                m_captureDone = true;
                close();
                if (self.isNull()) {
                    return;
                }
            }
            m_buttonHandler->updatePosition(m_selection->geometry());
            m_buttonHandler->show();
        } else {
            m_buttonHandler->hide();
        }
    });
    connect(m_selection, &SelectionWidget::visibilityChanged, this, [this]() {
        if (!m_selection->isVisible()) {
            // The border child vanished; repaint only the selection area
            // (plus margin for its handles) so the dimmed strips are
            // refreshed without blitting the whole desktop (P2).
            const QRect area = (m_context.selection | m_selection->geometry())
                                 .adjusted(-32, -32, 32, 32)
                                 .intersected(rect());
            update(area.isEmpty() ? rect() : area);
            if (!m_helpMessage.isEmpty()) {
                OverlayMessage::push(m_helpMessage);
            }
        }
    });
    if (!initialSelection.isNull()) {
        m_context.widgetOffset = mapToGlobal(QPoint(0, 0));
        initialSelection.translate(-m_context.widgetOffset.x(),
                                   -m_context.widgetOffset.y());
        // A --region can extend past the capture widget (e.g. an explicit
        // -n monitor overrides the region's screen). Clamp like the drag
        // path does, so the exported pixmap size matches the printed
        // geometry and handles stay on-screen; a fully-outside region
        // becomes empty (= no selection) instead of a bogus off-widget one.
        initialSelection = initialSelection.intersected(rect());
    }
    m_selection->setGeometry(initialSelection);
    m_selection->setVisible(!initialSelection.isNull());
    if (!initialSelection.isNull()) {
        m_context.selection = extendedRect(m_selection->geometry());
        // We are still inside the constructor and the widget is not shown
        // yet: the geometrySettled handler gates on isVisibleTo(this) and
        // its ACCEPT_ON_SELECT branch closes (WA_DeleteOnClose would
        // destroy this mid-constructor -- use-after-free). Defer the
        // settle until showEvent, where the re-emit is safe.
        m_pendingPresetSettle = true;
    }
}

void CaptureWidget::setState(CaptureToolButton* b)
{
    // Review D2: defense in depth -- a null-tool button is skipped in
    // initButtons(), but never activate one if it somehow reaches here.
    if (captureFailed() || !b || !b->tool()) {
        return;
    }

    commitCurrentTool();
    if (m_toolWidget && m_activeTool) {
        if (m_activeTool->isValid()) {
            pushToolToStack();
        } else {
            releaseActiveTool();
        }
    }
    // Snapshot everything the post-pressed() tail needs: pressed() can
    // synchronously close this widget (the Copy/Save/Pin/Accept/Exit
    // tools emit REQ_CLOSE_GUI), which deletes it -- and with it every
    // child, including b and its prototype tool. Reading b->tool() or
    // writing m_activeTool after that point is a use-after-free.
    CaptureTool* const buttonTool = b->tool();
    const bool wasActive = m_activeButton == b;
    // Audit D12/D13: any tool (re)activation supersedes a deferred
    // action-tool press (the user changed their mind during the wait).
    // Cancel unconditionally -- re-clicking an exporting tool re-arms
    // below when effects are still pending, and an empty-selection
    // re-click correctly drops the stale press.
    cancelPendingActionTool();
    if (m_activeButton != b) {
        auto backup = m_activeTool;
        // The tool is active during the pressed().
        // This must be done in order to handle tool requests correctly.
        m_activeTool = buttonTool;
        // Exporting action tools (the ones that emit REQ_CAPTURE_DONE_OK)
        // must be a no-op before any selection exists â€” reachable by
        // keyboard shortcuts, they would otherwise export the whole screen
        // and close the overlay. Exit also closes on press but exports
        // nothing, so it stays available (Ctrl+W must work with no
        // selection); drawing tools merely activate. This is the single gate.
        bool exportsSelection = false;
        switch (buttonTool->type()) {
            case CaptureTool::TYPE_ACCEPT:
            case CaptureTool::TYPE_COPY:
            case CaptureTool::TYPE_SAVE:
            case CaptureTool::TYPE_PIN:
            case CaptureTool::TYPE_OPEN_APP:
                exportsSelection = true;
                break;
#ifdef ENABLE_IMGUR
            case CaptureTool::TYPE_IMAGEUPLOADER:
                exportsSelection = true;
                break;
#endif
            default:
                break;
        }
        if (!exportsSelection || !extendedSelection().isEmpty()) {
            // Exporting action tools (Open App included) snapshot the
            // screenshot area directly in pressed(); flush pending effect
            // computes first so they never capture a placeholder.
            // Audit: defer through the export poll instead of blocking
            // here. flushPendingEffects() waits in waitForFinished(), so
            // clicking Copy/Save/Open-App while a large pixelate/invert
            // compute is in flight froze the UI for the rest of that
            // compute. Let the poll run pressed() the moment the effects
            // land -- the widget stays visible meanwhile, so the user
            // sees the overlay, not a frozen one. The timeout path in
            // pollPendingEffects() releases the pending state if the
            // compute never lands. (Audit D6: m_captureDone is NOT set
            // here -- pressed() sets it via REQ_CAPTURE_DONE_OK -- so
            // Esc/screen-removal during the wait still cancels.)
            if (exportsSelection && hasPendingEffects()) {
                // Audit D6: restore m_activeTool to the backup so no
                // action tool stays "active" while the overlay waits.
                // m_captureDone is deliberately NOT set yet: pressed()
                // sets it (REQ_CAPTURE_DONE_OK) when it runs, so Esc /
                // screen-removal during the wait still cancel instead of
                // deferring into an export. The poll simply runs
                // pressed() once the effects land.
                m_activeTool = backup;
                m_pendingActionTool = buttonTool;
                // Arm master's poll deadline (30 s flush) for the deferral.
                m_exportPollStart.start();
                m_exportPollExpired = false;
                m_exportPollTimer.start();
                return;
            }
            if (exportsSelection) {
                flushPendingEffects();
            }
            const QPointer<CaptureWidget> self(this);
            m_activeTool->pressed(m_context);
            // Audit: pressed() may have closed this widget (WA_DeleteOnClose
            // destroys it synchronously). Stop here -- every member below
            // (m_activeTool, b, its tool) is freed memory.
            if (self.isNull()) {
                return;
            }
        }
        m_activeTool = backup;
    }

    if (buttonTool->isSelectable()) {
        if (!wasActive) {
            if (m_activeButton) {
                m_activeButton->setChecked(false);
            }
            m_activeButton = b;
            m_activeButton->setChecked(true);
            m_panel->setActiveLayer(-1);
            m_panel->setToolWidget(buttonTool->configurationWidget());
        } else if (m_activeButton) {
            m_panel->clearToolWidget();
            m_activeButton->setChecked(false);
            m_activeButton = nullptr;
        }
        // Persist the previous tool's pending size/color before reloading
        // this tool's values from config (the snapshot in flush also
        // protects against loss, this just writes it out immediately).
        flushPersistToolSettings();
        m_context.toolSize = m_config.toolSize(activeButtonToolType());
        emit toolSizeChanged(m_context.toolSize);
        m_context.color = m_config.toolColor(activeButtonToolType());
        emit colorChanged(m_context.color);
        updateCursor();
        updateSelectionState();
        updateTool(buttonTool);
    }
}

void CaptureWidget::handleToolSignal(CaptureTool::Request r)
{
    if (captureFailed()) {
        return;
    }
    switch (r) {
        case CaptureTool::REQ_CLOSE_GUI:
            close();
            break;
        case CaptureTool::REQ_HIDE_GUI:
            hide();
            break;
        case CaptureTool::REQ_UNDO_MODIFICATION:
            undo();
            break;
        case CaptureTool::REQ_REDO_MODIFICATION:
            redo();
            break;
        case CaptureTool::REQ_SHOW_COLOR_PICKER:
            // TODO
            break;
        case CaptureTool::REQ_CAPTURE_DONE_OK:
            m_captureDone = true;
            break;
        case CaptureTool::REQ_CLEAR_SELECTION:
            if (m_panel->activeLayerIndex() >= 0) {
                m_panel->setActiveLayer(-1);
                drawToolsData(false);
            }
            break;
        case CaptureTool::REQ_ADD_CHILD_WIDGET:
            if (!m_activeTool) {
                break;
            }
            if (m_toolWidget) {
                m_toolWidget->hide();
                delete m_toolWidget;
                m_toolWidget = nullptr;
            }
            m_toolWidget = m_activeTool->widget();
            if (m_toolWidget) {
                makeChild(m_toolWidget);
                m_toolWidget->move(m_context.mousePos);
                m_toolWidget->show();
                m_toolWidget->setFocus();
            }
            break;
        case CaptureTool::REQ_ADD_EXTERNAL_WIDGETS:
            if (!m_activeTool) {
                break;
            } else {
                QWidget* w = m_activeTool->widget();
                if (w == nullptr) {
                    break;
                }
                w->setAttribute(Qt::WA_DeleteOnClose);
                w->activateWindow();
                w->show();
                Flameshot::instance()->setExternalWidget(true);
                // Clear the flag when the widget dies so a later capture in
                // the same process does not stay "external" forever.
                connect(w, &QObject::destroyed, Flameshot::instance(), []() {
                    Flameshot::instance()->setExternalWidget(false);
                });
            }
            break;
        case CaptureTool::REQ_INCREASE_TOOL_SIZE:
            setToolSize(m_context.toolSize + 1);
            break;
        case CaptureTool::REQ_DECREASE_TOOL_SIZE:
            setToolSize(m_context.toolSize - 1);
            break;
        case CaptureTool::REQ_COMMIT_CURRENT_TOOL: {
            const bool editingExistingTool =
              m_activeTool && m_activeTool->editMode();
            if (commitCurrentTool()) {
                if (editingExistingTool) {
                    m_panel->setToolWidget(nullptr);
                }
                drawToolsData();
                updateLayersPanel();
            }
            break;
        }
        case CaptureTool::REQ_REPAINT_EFFECT:
            if (captureFailed()) {
                break;
            }
            // An effect tool finished its background recompute (finding #6):
            // recompose so the real effect replaces the placeholder. Only
            // repaint -- do not commit the tool or close the capture.
            // Non-bumping: the install adopted the live generation, and a
            // fresh bump here would make its own key miss again (D1 loop).
            // drawToolsData() already invalidates every tool's padded
            // rect, so the old blanket update() just re-blitted the whole
            // desktop per completion for no visual gain.
            drawToolsData(true, QRect(), false);
            break;
        default:
            break;
    }
}

/**
 * Was setDrawThickness
 * - Update config options
 * - Update tool object thickness
 */
void CaptureWidget::onToolSizeChanged(int t)
{
    if (captureFailed()) {
        return;
    }

    m_context.toolSize = t;

    // Persist coalesced: wheel/slider ticks arrive at input rate and a
    // QSettings write per tick stalls the capture UI thread. The flush runs
    // 400 ms after the last change and again on destruction, so a size set
    // just before completing the capture is still saved.
    m_persistSize = true;
    m_persistSizeTool = activeButtonToolType();
    m_persistSizeValue = t;
    schedulePersistToolSettings();

    CaptureTool* tool = activeButtonTool();
    if (tool && tool->showMousePreview()) {
        setCursor(Qt::BlankCursor);
        tool->onSizeChanged(t);
    }

    // update tool size of object being drawn
    if (m_activeTool != nullptr) {
        updateTool(m_activeTool);
    }

    // update tool size of selected object
    auto toolItem = activeToolObject();
    if (toolItem) {
        const QRect oldRect = paddedUpdateRect(toolItem->boundingRect());
        // Audit: snapshot BEFORE mutating -- copy() reads live tool state,
        // so a post-mutation backup made undo of a size change a no-op.
        if (!m_existingObjectIsChanged) {
            m_captureToolObjectsBackup = m_captureToolObjects;
            m_existingObjectIsChanged = true;
        }
        // Change thickness; effects above this layer must recompute.
        toolItem->onSizeChanged(t);
        m_captureToolObjects.touchLayer(m_panel->activeLayerIndex());
        redrawFromLayer(m_panel->activeLayerIndex());
        update(oldRect);
        updateTool(toolItem);
    }

    // Repaint only the regions that can show artifacts after a size change:
    // the mouse preview (updateTool also clears its previous rect), the object
    // currently being drawn and the selected object. No full synchronous
    // repaint is needed.
    updateTool(activeButtonTool());
    if (m_activeTool) {
        update(paddedUpdateRect(m_activeTool->boundingRect()));
    }
    auto activeObject = activeToolObject();
    if (activeObject) {
        update(paddedUpdateRect(activeObject->boundingRect()));
    }
}

void CaptureWidget::schedulePersistToolSettings()
{
    m_persistTimer.start();
}

void CaptureWidget::flushPersistToolSettings()
{
    m_persistTimer.stop();
    if (m_persistSize) {
        m_config.setToolSize(m_persistSizeTool, m_persistSizeValue);
        m_persistSize = false;
    }
    if (m_persistColor) {
        m_config.setToolColor(m_persistColorTool, m_persistColorValue);
        m_persistColor = false;
    }
}

void CaptureWidget::setDrawColor(const QColor& c)
{
    if (captureFailed() || !m_panel) {
        return;
    }
    m_context.color = c;
    if (m_context.color.isValid()) {
        // Coalesced like the tool size: color-wheel drags emit continuously.
        m_persistColor = true;
        m_persistColorTool = activeButtonToolType();
        m_persistColorValue = c;
        schedulePersistToolSettings();
        emit colorChanged(c);
        // Update mouse preview
        updateTool(activeButtonTool());

        // change color for the active tool
        auto toolItem = activeToolObject();
        if (toolItem) {
            // Audit: snapshot before mutating, mirroring onToolSizeChanged
            // and the color-picker path, so side-panel color edits are
            // undoable instead of silently permanent.
            if (!m_existingObjectIsChanged) {
                m_captureToolObjectsBackup = m_captureToolObjects;
                m_existingObjectIsChanged = true;
            }
            // Change color; effects above this layer must recompute.
            toolItem->onColorChanged(c);
            m_captureToolObjects.touchLayer(m_panel->activeLayerIndex());
            redrawFromLayer(m_panel->activeLayerIndex());
        }
    }
}

void CaptureWidget::updateActiveLayer(int layer)
{
    // TODO - refactor this part, make all objects to work with
    // m_activeTool->isChanged() and remove m_existingObjectIsChanged
    if (m_activeTool && m_activeTool->type() == CaptureTool::TYPE_TEXT &&
        m_activeTool->isChanged()) {
        commitCurrentTool();
    }

    if (m_toolWidget) {
        // Release active tool if it is in the editing mode but not changed and
        // has editing widget (ex: text tool)
        releaseActiveTool();
    }

    if (m_existingObjectIsChanged) {
        m_existingObjectIsChanged = false;
        pushObjectsStateToUndoStack();
    }
    if (m_composedScreenshotKey != quint64(0) &&
        m_composedScreenshotKey == m_context.screenshot.cacheKey() &&
        !m_composedScreenshot.isNull()) {
        // Pure selection change over an unchanged object list: restore the
        // previous selection-handles area from the clean composite and draw
        // the new selection, instead of a full-screen copy + recompose.
        if (!m_lastSelectionRect.isEmpty()) {
            QPainter restorePainter(&m_context.screenshot);
            restorePainter.setClipRect(m_lastSelectionRect);
            restorePainter.drawPixmap(0, 0, m_composedScreenshot);
        }
        drawObjectSelection();
        if (const QPointer<CaptureTool> toolItem = activeToolObject()) {
            const QRect newSelectionRect =
              paddedUpdateRect(toolItem->boundingRect()).intersected(rect());
            // Repaint restored old-handle pixels as well as the new handles.
            update(m_lastSelectionRect.united(newSelectionRect));
            m_lastSelectionRect = newSelectionRect;
        } else {
            update(m_lastSelectionRect);
            m_lastSelectionRect = QRect();
        }
        // Every QPainter session advances the pixmap cache key, including
        // the restore/handles paints above. Re-record the LIVE key so
        // consecutive selection-only switches keep using the fast path;
        // external paints still mismatch and fall back to a full recompose
        // safely. The clean-composite key (m_cleanCompositeKey) is NOT
        // touched here: m_composedScreenshot itself did not change, only
        // the handles painted on top of the live screenshot did.
        m_composedScreenshotKey = m_context.screenshot.cacheKey();
    } else {
        drawToolsData();
    }
    updateSelectionState();
}

void CaptureWidget::onMoveCaptureToolUp(int captureToolIndex)
{
    invalidateDragBase();
    m_captureToolObjectsBackup = m_captureToolObjects;
    if (!m_captureToolObjects.move(captureToolIndex, captureToolIndex - 1)) {
        m_captureToolObjectsBackup.clear();
        return;
    }
    pushObjectsStateToUndoStack();
    drawToolsData();
    updateLayersPanel();
}

void CaptureWidget::onMoveCaptureToolDown(int captureToolIndex)
{
    invalidateDragBase();
    m_captureToolObjectsBackup = m_captureToolObjects;
    if (!m_captureToolObjects.move(captureToolIndex, captureToolIndex + 1)) {
        m_captureToolObjectsBackup.clear();
        return;
    }
    pushObjectsStateToUndoStack();
    drawToolsData();
    updateLayersPanel();
}

void CaptureWidget::selectAll()
{
    if (captureFailed() || !m_selection || !m_buttonHandler) {
        return;
    }
    m_selection->show();
    m_selection->setGeometry(rect());
    // Guard: geometrySettled may close this widget (ACCEPT_ON_SELECT);
    // m_buttonHandler below would then be freed.
    const QPointer<CaptureWidget> self(this);
    emit m_selection->geometrySettled();
    if (self.isNull()) {
        return;
    }
    m_buttonHandler->show();
    updateSelectionState();
}

void CaptureWidget::removeToolObject(int index)
{
    --index;
    if (index >= 0 && index < m_captureToolObjects.size()) {
        const QPointer<CaptureTool> removedTool =
          m_captureToolObjects.at(index);
        if (removedTool.isNull()) {
            return;
        }
        // in case this tool is circle counter
        const CaptureTool::Type currentToolType = removedTool->type();
        // Capture the dirty region NOW: removeAt() + the undo snapshot
        // below may delete the tool, so its bounds must be read before.
        QRect removedBounds = paddedUpdateRect(removedTool->boundingRect());
        m_captureToolObjectsBackup = m_captureToolObjects;
        update(removedBounds);
        if (currentToolType == CaptureTool::TYPE_CIRCLECOUNT) {
            int removedCircleCount = removedTool->count();
            m_context.circleCount = qBound(1, m_context.circleCount - 1, 999);
            // Decrement circle counter numbers starting from deleted circle.
            // setCount() clamps to [1, 999], so a count-1 bubble can never
            // underflow to UINT_MAX here.
            for (int cnt = 0; cnt < m_captureToolObjects.size(); cnt++) {
                auto toolItem = m_captureToolObjects.at(cnt);
                if (toolItem.isNull()) {
                    continue;
                }
                if (toolItem->type() != CaptureTool::TYPE_CIRCLECOUNT) {
                    continue;
                }
                auto circleTool = m_captureToolObjects.at(cnt);
                if (circleTool.isNull()) {
                    continue;
                }
                if (circleTool->count() >= removedCircleCount) {
                    // Renumbering changes this counter's pixels outside
                    // removedBounds; the dirty clip must cover it too,
                    // or drawToolsData() seeds those pixels from the
                    // previous composite and the old digit stays on
                    // screen and in the export.
                    removedBounds |=
                      paddedUpdateRect(circleTool->boundingRect());
                    circleTool->setCount(circleTool->count() - 1);
                }
            }
        }
        m_captureToolObjects.removeAt(index);
        pushObjectsStateToUndoStack();
        // Recompose only the removed tool's padded region: drawToolsData's
        // clean-composite gate falls back to a full recompose whenever the
        // clip is not contained in the recorded bounds (e.g. after handles
        // were painted), so this fast path cannot change the result.
        drawToolsData(true, removedBounds);
        updateLayersPanel();
    }
}

void CaptureWidget::initShortcuts()
{
    newShortcut(
      QKeySequence(m_config.shortcut("TYPE_UNDO")), this, SLOT(undo()));

    newShortcut(
      QKeySequence(m_config.shortcut("TYPE_REDO")), this, SLOT(redo()));

    newShortcut(QKeySequence(m_config.shortcut("TYPE_TOGGLE_PANEL")),
                this,
                SLOT(togglePanel()));
    newShortcut(QKeySequence(m_config.shortcut("TYPE_GRAB_COLOR")),
                this,
                SLOT(startColorGrab()));

    auto bindSelectionShortcut = [this](const char* keyName,
                                        void (SelectionWidget::*slot)()) {
        const auto shortcuts =
          newShortcut(QKeySequence(m_config.shortcut(keyName)), this, nullptr);
        for (auto* sc : shortcuts) {
            connect(sc, &QShortcut::activated, m_selection, slot);
        }
    };

    bindSelectionShortcut("TYPE_RESIZE_LEFT", &SelectionWidget::resizeLeft);
    bindSelectionShortcut("TYPE_RESIZE_RIGHT", &SelectionWidget::resizeRight);
    bindSelectionShortcut("TYPE_RESIZE_UP", &SelectionWidget::resizeUp);
    bindSelectionShortcut("TYPE_RESIZE_DOWN", &SelectionWidget::resizeDown);
    bindSelectionShortcut("TYPE_SYM_RESIZE_LEFT",
                          &SelectionWidget::symResizeLeft);
    bindSelectionShortcut("TYPE_SYM_RESIZE_RIGHT",
                          &SelectionWidget::symResizeRight);
    bindSelectionShortcut("TYPE_SYM_RESIZE_UP", &SelectionWidget::symResizeUp);
    bindSelectionShortcut("TYPE_SYM_RESIZE_DOWN",
                          &SelectionWidget::symResizeDown);

    bindSelectionShortcut("TYPE_MOVE_LEFT", &SelectionWidget::moveLeft);
    bindSelectionShortcut("TYPE_MOVE_RIGHT", &SelectionWidget::moveRight);
    bindSelectionShortcut("TYPE_MOVE_UP", &SelectionWidget::moveUp);
    bindSelectionShortcut("TYPE_MOVE_DOWN", &SelectionWidget::moveDown);

    newShortcut(
      QKeySequence(m_config.shortcut("TYPE_CANCEL")), this, SLOT(cancel()));

    newShortcut(QKeySequence(m_config.shortcut("TYPE_DELETE_CURRENT_TOOL")),
                this,
                SLOT(deleteCurrentTool()));

    newShortcut(QKeySequence(m_config.shortcut("TYPE_COMMIT_CURRENT_TOOL")),
                this,
                SLOT(commitCurrentTool()));

    newShortcut(QKeySequence(m_config.shortcut("TYPE_SELECT_ALL")),
                this,
                SLOT(selectAll()));

    newShortcut(Qt::Key_Escape, this, SLOT(deleteToolWidgetOrClose()));

    // Windows-ergonomic and alternate shortcuts (only added when unbound)
    addFallbackShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y),
                        [this]() { redo(); });

    if (m_toolButtons.contains(CaptureTool::TYPE_COPY)) {
        addFallbackShortcut(QKeySequence(Qt::CTRL | Qt::Key_Insert), [this]() {
            triggerToolButton(CaptureTool::TYPE_COPY);
        });

        if (m_context.request.tasks() == CaptureRequest::NO_TASK) {
            const QKeySequence returnSeq(Qt::Key_Return);
            const QKeySequence enterSeq(Qt::Key_Enter);
            if (!isShortcutInUse(returnSeq) && !isShortcutInUse(enterSeq)) {
                auto shortcuts = newShortcut(returnSeq, this, nullptr);
                for (auto* sc : shortcuts) {
                    connect(sc, &QShortcut::activated, this, [this]() {
                        if (m_selection && m_selection->isVisible() &&
                            !m_toolWidget &&
                            !(m_colorPicker && m_colorPicker->isVisible()) &&
                            !isTextInputFocused()) {
                            triggerToolButton(CaptureTool::TYPE_COPY);
                        }
                    });
                }
            }
        }
    }

    if (m_toolButtons.contains(CaptureTool::TYPE_EXIT)) {
        addFallbackShortcut(QKeySequence(Qt::CTRL | Qt::Key_W), [this]() {
            triggerToolButton(CaptureTool::TYPE_EXIT);
        });
    }

    if (m_toolButtons.contains(CaptureTool::TYPE_SIZEINCREASE)) {
        for (const QKeySequence& seq :
             { QKeySequence(Qt::Key_Equal),
               QKeySequence(Qt::Key_BracketRight),
               QKeySequence(Qt::CTRL | Qt::Key_Plus),
               QKeySequence(Qt::CTRL | Qt::Key_Equal) }) {
            // Audit N1: suppression while an editor is focused is handled
            // once, by the QShortcut event filter (tagShortcut) -- no
            // per-lambda focus check needed here.
            addFallbackShortcut(
              seq, [this]() { setToolSize(m_context.toolSize + 1); });
        }
    }

    if (m_toolButtons.contains(CaptureTool::TYPE_SIZEDECREASE)) {
        for (const QKeySequence& seq :
             { QKeySequence(Qt::Key_BracketLeft),
               QKeySequence(Qt::CTRL | Qt::Key_Minus) }) {
            addFallbackShortcut(
              seq, [this]() { setToolSize(m_context.toolSize - 1); });
        }
    }

    addFallbackShortcut(QKeySequence(Qt::Key_Backspace), [this]() {
        if (!m_toolWidget && !isTextInputFocused() && m_panel &&
            m_panel->activeLayerIndex() >= 0) {
            deleteCurrentTool();
        }
    });
}

void CaptureWidget::deleteCurrentTool()
{
    if (captureFailed() || !m_panel) {
        return;
    }
    int oldToolSize = m_context.toolSize;
    m_panel->slotButtonDelete(true);
    drawObjectSelection();
    if (oldToolSize != m_context.toolSize) {
        emit toolSizeChanged(m_context.toolSize);
    }
}

void CaptureWidget::updateSizeIndicator()
{
    if (m_showSelectionGeometry) {
        showxywh();
    }
    if (m_sizeIndButton) {
        const QRect& selection = extendedSelection();
        m_sizeIndButton->setText(QStringLiteral("%1\n%2")
                                   .arg(selection.width())
                                   .arg(selection.height()));
    }
}

void CaptureWidget::setCursorIfChanged(const QCursor& newCursor)
{
    // setCursor() constructs and applies the cursor even when unchanged;
    // updateCursor() runs per mouse-move, so skip the round-trip. Compare
    // the full QCursor (not just shape): a shape-only check would skip a
    // same-shape replacement cursor with a different pixmap.
    if (!(cursor() == newCursor)) {
        setCursor(newCursor);
    }
}

void CaptureWidget::updateCursor()
{
    if (captureFailed()) {
        return;
    }
    updateCursor(mapFromGlobal(QCursor::pos()));
}

void CaptureWidget::updateCursor(const QPoint& localPos)
{
    if (captureFailed()) {
        return;
    }
    if (m_colorPicker && m_colorPicker->isVisible()) {
        setCursorIfChanged(Qt::ArrowCursor);
    } else if (activeButtonToolType() == CaptureTool::TYPE_SELECT) {
        if (m_startMove) {
            setCursorIfChanged(Qt::ClosedHandCursor);
        } else if (m_captureToolObjects.size() > 0 &&
                   m_captureToolObjects.anyNear(localPos)) {
            // Hover only needs a cheap bounds test; the exact pixel-precise
            // find() stays for press/release selection.
            setCursorIfChanged(Qt::OpenHandCursor);
        } else {
            setCursorIfChanged(Qt::ArrowCursor);
        }
    } else if (m_activeButton != nullptr &&
               activeButtonToolType() != CaptureTool::TYPE_MOVESELECTION) {
        setCursorIfChanged(Qt::CrossCursor);
    } else if (m_selection->getMouseSide(localPos) !=
               SelectionWidget::NO_SIDE) {
        setCursorIfChanged(m_selection->cursor());
    } else if (activeButtonToolType() == CaptureTool::TYPE_MOVESELECTION) {
        setCursorIfChanged(Qt::OpenHandCursor);
    } else {
        setCursorIfChanged(Qt::CrossCursor);
    }
}

void CaptureWidget::updateSelectionState()
{
    if (captureFailed() || !m_selection) {
        return;
    }
    auto toolType = activeButtonToolType();
    if (toolType == CaptureTool::TYPE_MOVESELECTION) {
        m_selection->setIdleCentralCursor(Qt::OpenHandCursor);
        m_selection->setIgnoreMouse(false);
    } else {
        m_selection->setIdleCentralCursor(Qt::ArrowCursor);
        if (toolType == CaptureTool::NONE) {
            m_selection->setIgnoreMouse(m_panel->activeLayerIndex() != -1);
        } else {
            m_selection->setIgnoreMouse(true);
        }
    }
}

bool CaptureWidget::clearStalePreviewForTest()
{
    const bool hadStale =
      !m_lastPreviewRect.isEmpty() || !m_lastToolObjectRect.isEmpty();
    updateTool(nullptr);
    return hadStale && m_lastPreviewRect.isEmpty() &&
           m_lastToolObjectRect.isEmpty();
}

void CaptureWidget::updateTool(CaptureTool* tool)
{
    if (!tool || !tool->showMousePreview()) {
        // No preview to draw: clear any stale preview footprint (e.g. the
        // tool was deactivated with Esc after a hover) so it does not stay
        // frozen in the backing store looking like a stray annotation.
        const QRect stale = m_lastPreviewRect | m_lastToolObjectRect;
        if (!stale.isEmpty()) {
            update(stale.intersected(rect()));
        }
        m_lastPreviewRect = QRect();
        m_lastToolObjectRect = QRect();
        return;
    }

    // A small fixed margin suffices now that the old rectangles are included
    // explicitly; the previous code grew the preview to three times its size.
    constexpr int previewMargin = 20;
    const QRect previewRect = tool->mousePreviewRect(m_context).adjusted(
      -previewMargin, -previewMargin, previewMargin, previewMargin);
    const QRect toolObjectRect = paddedUpdateRect(tool->boundingRect());

    QRegion dirty;
    if (!previewRect.isEmpty()) {
        dirty += previewRect;
    }
    if (!toolObjectRect.isEmpty()) {
        dirty += toolObjectRect;
    }
    // Clear the previous positions without repainting them twice when they
    // coincide with the current ones.
    if (!m_lastPreviewRect.isEmpty() && m_lastPreviewRect != previewRect) {
        dirty += m_lastPreviewRect;
    }
    if (!m_lastToolObjectRect.isEmpty() &&
        m_lastToolObjectRect != toolObjectRect) {
        dirty += m_lastToolObjectRect;
    }
    if (!dirty.isEmpty()) {
        update(dirty);
    }

    m_lastPreviewRect = previewRect;
    m_lastToolObjectRect = toolObjectRect;
}

void CaptureWidget::updateLayersPanel()
{
    if (captureFailed() || !m_panel) {
        return;
    }
    m_panel->fillCaptureTools(m_captureToolObjects.captureToolObjects());
}

void CaptureWidget::pushToolToStack()
{
    // append current tool to the new state
    if (m_activeTool && m_activeButton) {
        disconnect(this,
                   &CaptureWidget::colorChanged,
                   m_activeTool,
                   &CaptureTool::onColorChanged);
        disconnect(this,
                   &CaptureWidget::toolSizeChanged,
                   m_activeTool,
                   &CaptureTool::onSizeChanged);
        if (m_panel->toolWidget()) {
            disconnect(m_panel->toolWidget(), nullptr, m_activeTool, nullptr);
        }

        // disable signal connect for updating layer because it may call this
        // function again on text objects
        m_panel->blockSignals(true);

        m_captureToolObjectsBackup = m_captureToolObjects;
        m_captureToolObjects.append(m_activeTool);
        pushObjectsStateToUndoStack();
        // Capture the committed tool's bounds BEFORE releaseActiveTool():
        // for a non-edit tool it deletes m_activeTool, and the bounds must
        // not be read off a deleted object.
        const QPointer<CaptureTool> committedTool =
          m_captureToolObjects.at(m_captureToolObjects.size() - 1);
        const QRect committedBounds =
          committedTool.isNull()
            ? paddedUpdateRect(QRect())
            : paddedUpdateRect(committedTool->boundingRect());
        const bool hadSelection = activeToolObject() != nullptr;
        releaseActiveTool();
        invalidateDragBase();
        if (hadSelection || !m_composedScreenshot.isNull()) {
            // Recomposite when an existing object's selection handles may have
            // been drawn onto m_context.screenshot, OR whenever a clean
            // composite exists to seed from. The handles are inside the
            // committed tool's padded bounds and the new tool's own bounds
            // are that same tool, so the edit is confined to the committed
            // tool's padded rect: pass it as the dirty region so
            // drawToolsData can take the dirty-rect path when the clean
            // composite is intact and the clip is contained in its bounds.
            // (Requiring a selected layer here made the dirty path
            // unreachable in practice: activating a drawing tool always
            // deselects the layer first, and the direct-paint branch below
            // also left m_composedScreenshot stale.)
            drawToolsData(false, committedBounds);
        } else if (auto newTool =
                     m_captureToolObjects.at(m_captureToolObjects.size() - 1)) {
            processPixmapWithTool(&m_context.screenshot, newTool);
            update(paddedUpdateRect(newTool->boundingRect()));
        }
        updateLayersPanel();

        // restore signal connection for updating layer
        m_panel->blockSignals(false);
    }
}

void CaptureWidget::invalidateDragBase()
{
    m_dragBase = QPixmap();
    m_dragBaseLayer = -1;
    m_dragDirtyRect = QRect();
}

void CaptureWidget::invalidateToolObjectsRegion()
{
    // Queue a repaint of the current objects' regions without recompositing.
    // Used before an undo/redo so that regions occupied only by the old object
    // list are cleared, while the single recomposite in setCaptureToolObjects
    // produces the final screenshot.
    for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
        if (!toolItem.isNull()) {
            update(paddedUpdateRect(toolItem->boundingRect()));
        }
    }
}

void CaptureWidget::redrawFromLayer(int layer)
{
    if (captureFailed()) {
        return;
    }
    const int count = m_captureToolObjects.size();
    QRect currentBounds;
    for (int index = layer; index < count; ++index) {
        const QPointer<CaptureTool> tool = m_captureToolObjects.at(index);
        if (!tool.isNull()) {
            currentBounds |= paddedUpdateRect(tool->boundingRect());
        }
    }

    bool freshBase = false;
    if (m_dragBase.isNull() || m_dragBaseLayer != layer) {
        // Objects below the dragged layer stay put while it moves, so compose
        // them once into the drag base. Release the old screenshot shares
        // first (same trick as drawToolsData). Audit D7: this does not
        // remove copies versus the old explicit .copy() - composing the
        // base into a shared origScreenshot detaches once, and painting the
        // dragged range into the shared screenshot detaches again. The win
        // is only that the base is composed once per drag, not per move.
        m_context.screenshot = QPixmap();
        m_composedScreenshot = QPixmap();
        m_composedScreenshotKey = 0;
        m_composedBounds = QRect();
        m_cleanCompositeKey = 0;
        m_dragBase = m_context.origScreenshot;
        if (layer > 0) {
            m_captureToolObjects.composeRange(m_dragBase, 0, layer);
        }
        m_dragBaseLayer = layer;
        m_context.screenshot = m_dragBase;
        m_dragDirtyRect = QRect();
        freshBase = true;
    } else {
        const QRect restoreRect =
          (m_dragDirtyRect | currentBounds).intersected(rect());
        if (!restoreRect.isEmpty()) {
            QPainter restorePainter(&m_context.screenshot);
            restorePainter.setClipRect(restoreRect);
            restorePainter.drawPixmap(0, 0, m_dragBase);
        }
    }

    // Audit P1/D3: the base below `layer` only changes on a fresh-base
    // frame (first drag frame, or a size/color edit of a below-effect
    // layer made before the drag). Suppressing the generation bump for
    // the whole drag is correct only on pure intra-drag moves over a
    // settled base: bump on the fresh frame so an effect tool above the
    // edited layer recomputes exactly once, then reuse its cache for the
    // remaining frames (the below layers are frozen for the rest of the
    // drag, so no per-frame pixelate/invert recompute).
    m_captureToolObjects.composeRange(
      m_context.screenshot, layer, count, QRect(), freshBase);
    // The moved object and the ones drawn over it can change, so refresh them
    const QRect repaintRect = m_dragDirtyRect | currentBounds;
    if (!repaintRect.isEmpty()) {
        update(repaintRect);
    }
    m_dragDirtyRect = currentBounds;
    drawObjectSelection();
}

int CaptureWidget::gridTileMargin(qreal scale)
{
    // A dot's outline reaches half a logical pixel past its top-left corner,
    // so the margin must cover at least that on every side
    return static_cast<int>(std::ceil(scale));
}

QImage CaptureWidget::renderGridTile(const QPointF& limit,
                                     qreal dpr,
                                     qreal scale,
                                     int gridSize,
                                     const QColor& color)
{
    if (limit.x() <= 0 || limit.y() <= 0) {
        return QImage();
    }
    // Dots sit on a lattice that starts at the grid origin. Pixel (0, 0) of the
    // tile is at (-margin, -margin) from that origin, and the tile extends past
    // the limit by the same margin, so no dot is clipped.
    const int margin = gridTileMargin(scale);
    const QSize tileSize(static_cast<int>(std::ceil(limit.x())) + 2 * margin,
                         static_cast<int>(std::ceil(limit.y())) + 2 * margin);

    // Round the physical tile size so it covers the whole logical tile at
    // fractional DPR instead of truncating a device pixel off the edge.
    QImage tile(
      QSize(qRound(tileSize.width() * dpr), qRound(tileSize.height() * dpr)),
      QImage::Format_ARGB32_Premultiplied);
    tile.setDevicePixelRatio(dpr);
    tile.fill(Qt::transparent);

    QPainter painter(&tile);
    painter.translate(margin, margin);
    drawGridDots(painter, limit, scale, gridSize, color);
    return tile;
}

void CaptureWidget::drawGridDots(QPainter& painter,
                                 const QPointF& limit,
                                 qreal scale,
                                 int gridSize,
                                 const QColor& color)
{
    if (scale <= 0.0 || gridSize <= 0 || limit.x() <= 0.0 || limit.y() <= 0.0) {
        return;
    }
    painter.setPen(color);
    painter.setBrush(QBrush(color));
    const qreal step = gridSize / scale;
    const qreal radius = 1.0 * scale;

    int startIx = 0;
    int startIy = 0;
    qreal maxX = limit.x();
    qreal maxY = limit.y();
    if (painter.hasClipping()) {
        const QRectF clip = painter.clipBoundingRect();
        startIx =
          qMax(0, static_cast<int>(std::floor((clip.left() - radius) / step)));
        startIy =
          qMax(0, static_cast<int>(std::floor((clip.top() - radius) / step)));
        maxX = qMin(maxX, clip.right() + radius);
        maxY = qMin(maxY, clip.bottom() + radius);
    }

    for (int iy = startIy;; ++iy) {
        const qreal y = iy * step;
        if (y >= maxY) {
            break;
        }
        for (int ix = startIx;; ++ix) {
            const qreal x = ix * step;
            if (x >= maxX) {
                break;
            }
            painter.drawEllipse(QRectF(x, y, radius, radius));
        }
    }
}

void CaptureWidget::drawGrid(QPainter& painter)
{
    if (m_gridSize <= 0) {
        return;
    }
    const auto scale{ m_context.screenshot.devicePixelRatio() };
    auto topLeft = mapToGlobal(m_context.selection.topLeft() / scale);
    // Audit: gridSize is in PHYSICAL pixels (drawGridDots steps by
    // gridSize/scale), so the lattice origin must align to physical grid
    // multiples in global physical space -- the old logical modulo landed
    // the origin off-lattice at fractional DPI (125%/150%/175%), exactly
    // like snapToGrid. Floor-modulo keeps negative monitors correct.
    const int gs = m_gridSize;
    const int physX = qRound(topLeft.x() * scale);
    const int physY = qRound(topLeft.y() * scale);
    topLeft.setX(qRound(
      (physX - CaptureGridTileCache::floorPhysicalModulo(physX, gs)) / scale));
    topLeft.setY(qRound(
      (physY - CaptureGridTileCache::floorPhysicalModulo(physY, gs)) / scale));
    topLeft = mapFromGlobal(topLeft);

    // Dots run from the grid origin up to the selection's far edge. The tile
    // depends only on this extent, so it is reused while the extent is the
    // same.
    const QPointF limit(m_context.selection.right() / scale - topLeft.x(),
                        m_context.selection.bottom() / scale - topLeft.y());
    QColor uicolor = m_uiColor;
    uicolor.setAlpha(100);

    const CaptureGridTileCache::Key key{
        limit, devicePixelRatioF(), scale, m_gridSize, uicolor.rgba()
    };
    const auto drawDirect = [&] {
        painter.save();
        painter.translate(topLeft);
        drawGridDots(painter, limit, scale, m_gridSize, uicolor);
        painter.restore();
    };

    if (!CaptureGridTileCache::supportsDevicePixelRatio(key.dpr, key.scale)) {
        m_gridTileCache.clear();
        drawDirect();
        return;
    }

    // Audit: a dense lattice (grid 5 on a 4K selection ≈ 330k dot draws)
    // made the FIRST paint pay the full per-dot cost before the tile
    // promoted on the second identical paint. Build the tile on first
    // paint when the estimated dot count is large.
    // Audit D7: request() must be called ONCE per paint and its result
    // reused. Calling it twice consumed the pending key immediately
    // (DrawDirect -> BuildTile), rendering a tile on every new extent --
    // including per-frame during selection-resize drags.
    const auto request = m_gridTileCache.request(key);
    const bool buildNow =
      request == CaptureGridTileCache::Request::BuildTile ||
      (request == CaptureGridTileCache::Request::DrawDirect &&
       CaptureGridTileCache::shouldBuildTileNow(key, 20000));
    if (request == CaptureGridTileCache::Request::UseCachedTile) {
        const int margin = gridTileMargin(scale);
        painter.drawImage(topLeft - QPoint(margin, margin),
                          m_gridTileCache.tile());
        return;
    }
    if (buildNow) {
        m_gridTileCache.setTile(
          key, renderGridTile(limit, key.dpr, scale, m_gridSize, uicolor));
        if (!m_gridTileCache.tile().isNull()) {
            const int margin = gridTileMargin(scale);
            painter.drawImage(topLeft - QPoint(margin, margin),
                              m_gridTileCache.tile());
            return;
        }
    }
    drawDirect();
}

void CaptureWidget::updateMagnifierArea()
{
    // The loupe and its color readout stay inside this box around the cursor
    // (see MagnifierWidget::reach), so only this box and the previous one need
    // repainting
    const int reach = MagnifierWidget::reach;
    const QPoint cursor = mapFromGlobal(QCursor::pos());
    const QRect area(cursor - QPoint(reach, reach),
                     QSize(2 * reach, 2 * reach));
    m_magnifier->update(area.united(m_magnifierArea));
    m_magnifierArea = area;
}

void CaptureWidget::drawToolsData(bool drawSelection,
                                  const QRect& dirtyRect,
                                  bool bumpGeneration)
{
    invalidateDragBase();

    // Dirty-rect recompose (perf): when the caller supplies the exact
    // region its edit touches (the committed tool's padded bounds,
    // tool-logical px) AND the clean composite of the outgoing object list
    // is still intact, only that region is rebuilt: seed the scratch from
    // the clean composite, restore the clip from origScreenshot, and
    // recompose the tools intersecting it. Outside the region nothing
    // changed, so the result is identical to a full recompose, without
    // recomposing every tool. Effect tools sample the pixmap cacheKey at
    // compose entry and read only their own region, so the restricted
    // compose cannot skip their invalidation (a below-effect edit inside
    // the clip changes the entry key, exactly as a full compose would).
    //
    // The LIVE screenshot is deliberately not gated on: when a layer was
    // selected, its handles were painted onto it, advancing its cache key
    // (recorded in m_composedScreenshotKey) past the clean key -- gating
    // on that made this path unreachable in the exact case it exists for.
    // The scratch is seeded from the clean composite, so handle pixels
    // never enter the result anywhere, inside or outside the clip. What
    // must hold: the clean composite's own key still equals
    // m_cleanCompositeKey (recorded before any handle paint), and the
    // clip is contained in the recorded tool bounds (containment, not
    // equality: the padded commit clip is normally a subset of the
    // outgoing union). No handle-rect gate: seeding from the clean
    // composite already removes handle pixels outside the clip.
    // ANTIALIASING NOTE: recomposing intersecting tools under a clip
    // changes edge antialiasing where a tool's strokes straddle the clip
    // boundary (the clipped paint self-overlaps differently than an
    // unclipped one -- a few intensity steps on edge pixels, verified in
    // the regression test). That is acceptable for a perf path; exact
    // pixel equality with a full recompose would require the clip to
    // fully contain every intersecting tool's bounds, which the
    // containment gate already requires for the COMMITTED tool -- the
    // straddle happens for OTHER tools the clip merely overlaps.
    const QRect clip = dirtyRect.intersected(m_context.origScreenshot.rect());
    const bool canDirty =
      !clip.isEmpty() && m_cleanCompositeKey != quint64(0) &&
      !m_composedScreenshot.isNull() &&
      m_composedScreenshot.size() == m_context.origScreenshot.size() &&
      m_composedScreenshot.cacheKey() == m_cleanCompositeKey &&
      m_composedBounds.intersected(m_context.origScreenshot.rect())
        .contains(clip);

    if (canDirty) {
        // Keep the previous composite alive across the release below; the
        // restore copies from it by value (same underlying buffer, shared).
        const QPixmap previousComposite = m_composedScreenshot;
        // Capture the clean key BEFORE zeroing it below (upstream D5 +
        // audit P5): the seed-skip check compares the scratch key against
        // the value the previous composite was recorded with, and reading
        // the zeroed member there made the skip permanently false.
        const quint64 previousCleanKey = m_cleanCompositeKey;
        // Release the previous shares so the scratch paints without a
        // full-screen detach (see the full-recompose path below).
        m_context.screenshot = QPixmap();
        m_composedScreenshot = QPixmap();
        m_composedScreenshotKey = 0;
        m_cleanCompositeKey = 0;
        if (m_recomposeScratch.size() != m_context.origScreenshot.size() ||
            m_recomposeScratch.isNull()) {
            m_recomposeScratch = QPixmap(m_context.origScreenshot.size());
            m_recomposeScratch.setDevicePixelRatio(
              m_context.origScreenshot.devicePixelRatio());
        }
        {
            // Seed: when the scratch already holds the previous composite
            // outside the clip (back-to-back dirty recomposes leave it in
            // exactly that state), skip the full-screen seed copy and only
            // restore the clip from origScreenshot. Otherwise seed from the
            // previous composite as before. Either way the clip restore
            // uses Source (replace) with the pristine desktop, and
            // intersecting tools repaint over it exactly once -- matching a
            // full recompose pixel-for-pixel. (Tools are tested with
            // SourceOver against the restored pixels; antialiased arrow
            // edges blend once, as in the full path.)
            QPainter copyPainter(&m_recomposeScratch);
            copyPainter.setCompositionMode(QPainter::CompositionMode_Source);
            const bool scratchHoldsComposite =
              previousCleanKey != quint64(0) &&
              m_recomposeScratch.size() == previousComposite.size() &&
              m_recomposeScratch.cacheKey() == previousCleanKey;
            if (!scratchHoldsComposite) {
                copyPainter.drawPixmap(0, 0, previousComposite);
            }
            copyPainter.setClipRect(clip);
            copyPainter.setCompositionMode(QPainter::CompositionMode_Source);
            copyPainter.drawPixmap(0, 0, m_context.origScreenshot);
        }
        QPixmap& pixmapItem = m_recomposeScratch;
        m_captureToolObjects.composeRange(
          pixmapItem, 0, m_captureToolObjects.size(), clip, bumpGeneration);
        for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
            if (!toolItem.isNull()) {
                update(paddedUpdateRect(toolItem->boundingRect()));
            }
        }

        m_context.screenshot = pixmapItem;
        m_composedScreenshot = pixmapItem;
        // Record the CLEAN key before any handle paint below.
        m_cleanCompositeKey = m_composedScreenshot.cacheKey();
        ++m_dirtyRecomposeCount;
        m_lastSelectionRect = QRect();
        if (drawSelection) {
            drawObjectSelection();
            // Record where the handles were painted so the next
            // selection-only switch can restore exactly that area from
            // the clean composite.
            if (const QPointer<CaptureTool> toolItem = activeToolObject()) {
                m_lastSelectionRect = paddedUpdateRect(toolItem->boundingRect())
                                        .intersected(rect());
            }
        }
        // Record the live key for the selection fast path. The incoming
        // tool's bounds lie inside the clip, which the gate required to be
        // inside the recorded bounds, so the union is unchanged.
        m_composedScreenshotKey = m_context.screenshot.cacheKey();
        return;
    }

    // Full recompose. Release the previous shares first:
    // m_context.screenshot and m_composedScreenshot hold this buffer's
    // data, and QPainter would detach (full-screen copy) on the first
    // paint into shared data. With the shares released the scratch is
    // uniquely owned, so the copy and composeRange below paint in place
    // with no fresh detach each call (undo/redo/delete/commit all funnel
    // here).
    m_context.screenshot = QPixmap();
    m_composedScreenshot = QPixmap();
    m_composedScreenshotKey = 0;
    m_composedBounds = QRect();
    m_cleanCompositeKey = 0;
    if (m_recomposeScratch.size() != m_context.origScreenshot.size() ||
        m_recomposeScratch.isNull()) {
        m_recomposeScratch = QPixmap(m_context.origScreenshot.size());
        m_recomposeScratch.setDevicePixelRatio(
          m_context.origScreenshot.devicePixelRatio());
    }
    {
        QPainter copyPainter(&m_recomposeScratch);
        copyPainter.setCompositionMode(QPainter::CompositionMode_Source);
        copyPainter.drawPixmap(0, 0, m_context.origScreenshot);
    }
    QPixmap& pixmapItem = m_recomposeScratch;
    m_captureToolObjects.composeRange(
      pixmapItem, 0, m_captureToolObjects.size(), QRect(), bumpGeneration);
    QRect composedBounds;
    for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
        if (!toolItem.isNull()) {
            update(paddedUpdateRect(toolItem->boundingRect()));
            // Union the PADDED bounds (the same padding the dirty caller
            // applies), not the raw bounds: the gate compares a padded
            // commit clip against this union, and an unpadded union can
            // never contain a padded clip that reaches the seed's own
            // edge (the new arrow at y=97 vs the seed's padded handle
            // top at y=77 in the regression test).
            composedBounds |= paddedUpdateRect(toolItem->boundingRect());
        }
    }

    m_context.screenshot = pixmapItem;
    m_composedScreenshot = pixmapItem;
    // Record the CLEAN key before any handle paint below, plus the
    // composed bounds, so a later commit whose edit is confined to this
    // region can take the dirty path.
    m_cleanCompositeKey = m_composedScreenshot.cacheKey();
    m_composedBounds = composedBounds;
    m_lastSelectionRect = QRect();
    if (drawSelection) {
        drawObjectSelection();
        // Record where the handles were painted so the next selection-only
        // switch can restore exactly that area from the clean composite.
        if (const QPointer<CaptureTool> toolItem = activeToolObject()) {
            m_lastSelectionRect =
              paddedUpdateRect(toolItem->boundingRect()).intersected(rect());
        }
    }
    // Record the live key for the selection fast path: a later
    // selection-only change is valid while this key still matches (any
    // object edit changes the pixmap).
    m_composedScreenshotKey = m_context.screenshot.cacheKey();
}

void CaptureWidget::drawObjectSelection()
{
    auto toolItem = activeToolObject();
    if (toolItem && !toolItem->editMode()) {
        QPainter painter(&m_context.screenshot);
        toolItem->drawObjectSelection(painter);
        // TODO move this elsewhere
        if (m_context.toolSize != toolItem->size()) {
            int userSize = toolItem->size();
            // MarkerTool stores its thickness with kThicknessPadding baked
            // in; never feed that back as the user-facing tool size, or every
            // select-then-adjust cycle drifts the persisted size up.
            if (toolItem->type() == CaptureTool::TYPE_MARKER) {
                userSize = qMax(1, userSize - MarkerTool::kThicknessPadding);
            }
            m_context.toolSize = userSize;
        }
        // The Select tool stays checked so several objects can be picked up in
        // a row; every other tool is one-shot and hands control back to the
        // object selection mode.
        if (activeToolObject() && m_activeButton &&
            activeButtonToolType() != CaptureTool::TYPE_SELECT) {
            uncheckActiveTool();
        }
    }
}

void CaptureWidget::processPixmapWithTool(QPixmap* pixmap, CaptureTool* tool)
{
    QPainter painter(pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    tool->process(painter, *pixmap);
}

CaptureTool* CaptureWidget::activeButtonTool() const
{
    if (m_activeButton == nullptr) {
        return nullptr;
    }
    return m_activeButton->tool();
}

CaptureTool::Type CaptureWidget::activeButtonToolType() const
{
    auto* activeTool = activeButtonTool();
    if (activeTool == nullptr) {
        return CaptureTool::NONE;
    }
    return activeTool->type();
}

QPoint CaptureWidget::snapToGrid(const QPoint& point) const
{
    if (m_gridSize <= 0) {
        return point;
    }
    QPoint snapPoint = mapToGlobal(point);

    const int gridSize = qMax(1, m_gridSize);
    // Audit: gridSize is physical pixels (drawGridDots steps by
    // gridSize/scale). Snapping in logical pixels landed endpoints off the
    // drawn dots at every non-1.0 DPI. Snap in physical space instead, so
    // a snapped point always lies on the drawn lattice.
    const qreal scale = m_context.screenshot.devicePixelRatio();
    snapPoint.setX(CaptureGridTileCache::snapCoordinateToPhysicalGrid(
      snapPoint.x(), scale, gridSize));
    snapPoint.setY(CaptureGridTileCache::snapCoordinateToPhysicalGrid(
      snapPoint.y(), scale, gridSize));

    return mapFromGlobal(snapPoint);
}

QPointer<CaptureTool> CaptureWidget::activeToolObject()
{
    if (captureFailed() || !m_panel) {
        return nullptr;
    }
    return m_captureToolObjects.at(m_panel->activeLayerIndex());
}

void CaptureWidget::makeChild(QWidget* w)
{
    w->setParent(this);
    w->installEventFilter(m_eventFilter);
}

void CaptureWidget::restoreCircleCountState()
{
    int largest = 0;
    for (int cnt = 0; cnt < m_captureToolObjects.size(); cnt++) {
        auto toolItem = m_captureToolObjects.at(cnt);
        if (toolItem.isNull()) {
            continue;
        }
        if (toolItem->type() != CaptureTool::TYPE_CIRCLECOUNT) {
            continue;
        }
        if (toolItem->count() > largest) {
            largest = toolItem->count();
        }
    }
    m_context.circleCount = qBound(1, largest + 1, 999);
}

/**
 * @brief Wrapper around `new QShortcut`, properly handling Enter/Return.
 */
QList<QShortcut*> CaptureWidget::newShortcut(const QKeySequence& key,
                                             QWidget* parent,
                                             const char* slot)
{
    QList<QShortcut*> shortcuts;
    if (key.isEmpty()) {
        return shortcuts;
    }
    QString strKey = key.toString();
    if (strKey.contains("Enter") || strKey.contains("Return")) {
        strKey.replace("Enter", "Return");
        shortcuts << new QShortcut(strKey, parent, slot);
        strKey.replace("Return", "Enter");
        shortcuts << new QShortcut(strKey, parent, slot);
    } else {
        shortcuts << new QShortcut(key, parent, slot);
    }
    // Audit: main capture bindings must not fire while a text editor has
    // focus (single letters / Space / Return would be swallowed mid-typing).
    // They keep WindowShortcut context but activations are filtered below.
    // Escape stays unfiltered here so it can reach the text widget and the
    // side-panel focus-clearing path.
    for (QShortcut* sc : shortcuts) {
        if (sc->key() != QKeySequence(Qt::Key_Escape)) {
            tagShortcut(sc);
        }
    }
    return shortcuts;
}

void CaptureWidget::tagShortcut(QShortcut* shortcut)
{
    shortcut->setProperty("slickshot.editorSafe", true);
    // Audit D1: QEvent::Shortcut is delivered to the QShortcut object, so
    // the filter must be installed on the shortcut itself -- installing it
    // on the capture widget (installEventFilter(this)) never receives them.
    shortcut->installEventFilter(this);
}

bool CaptureWidget::eventFilter(QObject* obj, QEvent* event)
{
    if (event != nullptr && event->type() == QEvent::Shortcut) {
        if (auto* sc = qobject_cast<QShortcut*>(obj)) {
            // Audit: while a text editor has focus, drop editor-safe
            // shortcuts (tool switches, size keys, undo, ...) so typing is
            // never swallowed -- EXCEPT the commit-current-tool shortcut
            // (Enter by default, configured as TYPE_COMMIT_CURRENT_TOOL),
            // which must reach the editor to commit the text. Everything
            // else still reaches plain key handling in the editor.
            if (sc->property("slickshot.editorSafe").toBool() &&
                isTextInputFocused()) {
                const QString commit =
                  m_config.shortcut(QStringLiteral("TYPE_COMMIT_CURRENT_TOOL"));
                // Audit D2: newShortcut creates both Return and Enter
                // variants; normalize both sides so the numpad Enter form
                // of the commit key is exempted too.
                const QString scKey = sc->key().toString().replace(
                  QStringLiteral("Enter"), QStringLiteral("Return"));
                const QString commitKey =
                  QKeySequence(commit).toString().replace(
                    QStringLiteral("Enter"), QStringLiteral("Return"));
                if (commit.isEmpty() || scKey != commitKey) {
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}

bool CaptureWidget::isShortcutInUse(const QKeySequence& key) const
{
    if (key.isEmpty()) {
        return true;
    }
    const auto existing = findChildren<QShortcut*>();
    for (const QShortcut* sc : existing) {
        if (!sc->key().isEmpty() && sc->key() == key) {
            return true;
        }
    }
    return false;
}

void CaptureWidget::addFallbackShortcut(const QKeySequence& key,
                                        const std::function<void()>& handler)
{
    if (isShortcutInUse(key)) {
        return;
    }
    auto shortcuts = newShortcut(key, this, nullptr);
    for (auto* sc : shortcuts) {
        connect(sc, &QShortcut::activated, this, handler);
    }
}

void CaptureWidget::triggerToolButton(CaptureTool::Type type)
{
    auto it = m_toolButtons.constFind(type);
    if (it != m_toolButtons.constEnd() && it.value()) {
        setState(it.value());
    }
}

bool CaptureWidget::isTextInputFocused() const
{
    QWidget* fw = QApplication::focusWidget();
    return qobject_cast<QLineEdit*>(fw) != nullptr ||
           qobject_cast<QTextEdit*>(fw) != nullptr ||
           qobject_cast<QAbstractSpinBox*>(fw) != nullptr;
}

void CaptureWidget::activateCaptureWindow()
{
    raise();
    activateWindow();
    setFocus(Qt::ActiveWindowFocusReason);

#if defined(Q_OS_WIN)
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) {
        return;
    }
    HWND fgHwnd = GetForegroundWindow();
    if (fgHwnd == hwnd) {
        return;
    }

    DWORD fgThread = fgHwnd ? GetWindowThreadProcessId(fgHwnd, nullptr) : 0;
    DWORD curThread = GetCurrentThreadId();
    if (fgThread != 0 && fgThread != curThread) {
        AttachThreadInput(curThread, fgThread, TRUE);
        SetForegroundWindow(hwnd);
        BringWindowToTop(hwnd);
        SetFocus(hwnd);
        AttachThreadInput(curThread, fgThread, FALSE);
    } else {
        SetForegroundWindow(hwnd);
        BringWindowToTop(hwnd);
        SetFocus(hwnd);
    }
#endif
}

void CaptureWidget::togglePanel()
{
    if (captureFailed() || !m_panel) {
        return;
    }
    m_panel->toggle();
}

void CaptureWidget::childEnter()
{
    m_previewEnabled = false;
    if (m_magnifier) {
        m_magnifier->hide();
    }
    if (m_showCrosshairLines && !m_crosshairPos.isNull()) {
        updateCrosshairStrips(m_crosshairPos);
        m_crosshairPos = QPoint();
    }
    updateTool(activeButtonTool());
}

void CaptureWidget::childLeave()
{
    m_previewEnabled = true;
    updateTool(activeButtonTool());
}

void CaptureWidget::setCaptureToolObjects(
  const CaptureToolObjects& captureToolObjects)
{
    if (captureFailed()) {
        return;
    }
    // Used for undo/redo. Recompose only the region the swap touches:
    // the union of the outgoing and incoming padded tool bounds,
    // captured BEFORE the assignment replaces the working list (the
    // incoming tools' bounds survive the copy). drawToolsData()'s
    // clean-composite gate falls back to a full recompose whenever the
    // clip is not contained in the recorded bounds, so passing a large
    // or empty region is always safe.
    QRect dirtyBounds;
    for (const auto& toolItem : m_captureToolObjects.captureToolObjects()) {
        if (!toolItem.isNull()) {
            dirtyBounds |= paddedUpdateRect(toolItem->boundingRect());
        }
    }
    for (const auto& toolItem : captureToolObjects.captureToolObjects()) {
        if (!toolItem.isNull()) {
            dirtyBounds |= paddedUpdateRect(toolItem->boundingRect());
        }
    }
    m_captureToolObjects = captureToolObjects;
    updateLayersPanel();
    drawToolsData(true, dirtyBounds);
}

QList<QPointer<CaptureTool>> CaptureWidget::captureToolObjects() const
{
    return m_captureToolObjects.captureToolObjects();
}

void CaptureWidget::undo()
{
    if (m_activeTool &&
        (m_activeTool->isChanged() || m_activeTool->editMode())) {
        // Remove selection on undo, at the same time commit current tool will
        // be called
        m_panel->setActiveLayer(-1);
    }

    // Mark the regions of the outgoing object list dirty, then let the single
    // recomposite in setCaptureToolObjects() (invoked by the undo command)
    // produce the final screenshot. Recompositing before and after the undo
    // was redundant, and the outgoing regions are covered by the invalidation
    // above.
    invalidateToolObjectsRegion();
    m_undoStack.undo();
    updateLayersPanel();

    restoreCircleCountState();
}

void CaptureWidget::redo()
{
    // invalidateToolObjectsRegion() already queued repaints of the old
    // objects and setCaptureToolObjects() (via drawToolsData) queues the
    // new ones, so a blanket update() here only blits the whole desktop
    // again (P2).
    invalidateToolObjectsRegion();
    m_undoStack.redo();
    updateLayersPanel();

    restoreCircleCountState();
}

void CaptureWidget::cancel()
{
    if (captureFailed()) {
        return;
    }
    // Audit D12: Ctrl+Backspace must cancel a deferred action-tool press
    // even when no button is active (the uncheck branch is skipped then).
    cancelPendingActionTool();
    if (m_activeButton != nullptr) {
        uncheckActiveTool();
    }
    if (m_panel) {
        m_panel->setActiveLayer(-1);
    }
    if (m_toolWidget) {
        m_toolWidget->hide();
        delete m_toolWidget;
        m_toolWidget = nullptr;
        if (isVisible() && !isTextInputFocused()) {
            setFocus(Qt::OtherFocusReason);
        }
    }
    if (m_selection) {
        m_selection->hide();
        // No lifetime guard needed here (unlike the other emit sites): the
        // just-hidden selection bars the handler's ACCEPT_ON_SELECT close
        // branch (isVisibleTo check), and nothing follows the emit.
        emit m_selection->geometrySettled();
    }
}

QRect CaptureWidget::extendedSelection() const
{
    // Audit: cancel() hides the selection but keeps its geometry; a hidden
    // stale rect must not satisfy the export gate in setState().
    if (m_selection == nullptr || m_selection->isHidden()) {
        return {};
    }
    QRect r = m_selection->geometry();
    return extendedRect(r);
}

QRect CaptureWidget::extendedRect(const QRect& r) const
{
    return GeometryUtils::logicalToPixmap(
      r, m_context.screenshot.devicePixelRatio());
}

QRect CaptureWidget::paddedUpdateRect(const QRect& r) const
{
    if (r.isNull()) {
        return r;
    } else {
        return r + QMargins(kToolBoundsPadding,
                            kToolBoundsPadding,
                            kToolBoundsPadding,
                            kToolBoundsPadding);
    }
}

void CaptureWidget::drawErrorMessage(const QString& msg, QPainter* painter)
{
    auto textRect = painter->fontMetrics().boundingRect(msg);
    int w = textRect.width(), h = textRect.height();
    textRect = {
        size().width() - w - 10, size().height() - h - 5, w + 100, h + 100
    };
    // No logging/fallback variant: paintEvent reaches here on every frame
    // while unfocused/in-error, and a cursor off-screen (or a dead screen)
    // must not spam qCritical per paint. Null is tolerated below.
    QScreen* currentScreen = QGuiAppCurrentScreen().currentScreenOrNull();
    const QPoint cursorGlobal =
      currentScreen ? QCursor::pos(currentScreen) : QCursor::pos();

    if (!textRect.contains(mapFromGlobal(cursorGlobal))) {
        QColor textColor(Qt::white);
        painter->setPen(textColor);
        painter->drawText(textRect, msg);
    }
}

void CaptureWidget::updateCrosshairStrips(const QPoint& pos)
{
    if (pos.isNull()) {
        return;
    }
    update(QRect(0, pos.y() - 1, width(), 3));
    update(QRect(pos.x() - 1, 0, 3, height()));
}

void CaptureWidget::drawCrosshairLines(QPainter& painter)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(QColor(0, 0, 0, 120), 1));
    painter.drawLine(
      0, m_crosshairPos.y() + 1, width(), m_crosshairPos.y() + 1);
    painter.drawLine(
      m_crosshairPos.x() + 1, 0, m_crosshairPos.x() + 1, height());

    QColor lineColor = m_uiColor;
    lineColor.setAlpha(200);
    painter.setPen(QPen(lineColor, 1));
    painter.drawLine(0, m_crosshairPos.y(), width(), m_crosshairPos.y());
    painter.drawLine(m_crosshairPos.x(), 0, m_crosshairPos.x(), height());
    painter.restore();
}

void CaptureWidget::drawInactiveRegion(QPainter* painter)
{
    const QColor overlayColor(0, 0, 0, m_opacity);
    const QRect full = rect();
    if (!m_selection || !m_selection->isVisible()) {
        painter->fillRect(full, overlayColor);
        return;
    }

    const QRect r = m_selection->geometry().normalized().intersected(full);
    if (r.isEmpty()) {
        painter->fillRect(full, overlayColor);
        return;
    }

    // Top, bottom, left, and right strips around the selection without
    // allocating a QRegion or stroking a border.
    if (r.top() > full.top()) {
        painter->fillRect(full.left(),
                          full.top(),
                          full.width(),
                          r.top() - full.top(),
                          overlayColor);
    }
    if (r.bottom() < full.bottom()) {
        painter->fillRect(full.left(),
                          r.bottom() + 1,
                          full.width(),
                          full.bottom() - r.bottom(),
                          overlayColor);
    }
    if (r.left() > full.left()) {
        painter->fillRect(full.left(),
                          r.top(),
                          r.left() - full.left(),
                          r.height(),
                          overlayColor);
    }
    if (r.right() < full.right()) {
        painter->fillRect(r.right() + 1,
                          r.top(),
                          full.right() - r.right(),
                          r.height(),
                          overlayColor);
    }
}
