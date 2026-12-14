// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// Based on Lightscreen areadialog.h, Copyright 2017  Christian Kaiser
// <info@ckaiser.com.ar> released under the GNU GPL2
// <https://www.gnu.org/licenses/gpl-2.0.txt>

// Based on KDE's KSnapshot regiongrabber.cpp, revision 796531, Copyright 2007
// Luca Gugelmann <lucag@student.ethz.ch> released under the GNU LGPL
// <http://www.gnu.org/licenses/old-licenses/library.txt>

#pragma once

#include "tools/capturecontext.h"
#include "tools/capturetool.h"
#include "utils/confighandler.h"
#include "widgets/capture/buttonhandler.h"
#include "widgets/capture/capturegridtilecache.h"
#include "widgets/capture/capturetoolbutton.h"
#include "widgets/capture/capturetoolobjects.h"
#include "widgets/capture/magnifierwidget.h"
#include "widgets/capture/selectionwidget.h"

#include <QElapsedTimer>
#include <QFontMetrics>
#include <QImage>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>
#include <QUndoStack>
#include <QWidget>
#include <functional>

class QLabel;
class QPaintEvent;
class QResizeEvent;
class QMouseEvent;
class QScreen;
class QShortcut;
class QNetworkAccessManager;
class QNetworkReply;
class ColorPicker;
class NotifierBox;
class HoverEventFilter;
struct AppUpdateInfo;
#if !defined(DISABLE_UPDATE_CHECKER)
class UpdateNotificationWidget;
#endif
class UtilityPanel;
class SidePanelWidget;

class CaptureWidget : public QWidget
{
    Q_OBJECT

public:
    explicit CaptureWidget(const CaptureRequest& req,
                           bool fullScreen = true,
                           QWidget* parent = nullptr);
    ~CaptureWidget();

    QPixmap pixmap();
    bool isCaptureValid() const { return !m_captureFailed; }
    // Number of dirty-rect recomposes drawToolsData() has taken (tests).
    int dirtyRecomposeCount() const { return m_dirtyRecomposeCount; }
    void activateCaptureWindow();
    void setCaptureToolObjects(const CaptureToolObjects& captureToolObjects);
    // Read-only view of the annotation layers, used by the UI tests.
    [[nodiscard]] QList<QPointer<CaptureTool>> captureToolObjects() const;
#if !defined(DISABLE_UPDATE_CHECKER)
    void showAppUpdateNotification(const AppUpdateInfo& info);
#endif

public slots:
    bool commitCurrentTool();
    void deleteToolWidgetOrClose();

signals:
    void colorChanged(const QColor& c);
    void toolSizeChanged(int size);

private slots:
    void undo();
    void redo();
    void cancel();
    void togglePanel();
    void childEnter();
    void childLeave();

    void deleteCurrentTool();

    void setState(CaptureToolButton* b);
    void handleToolSignal(CaptureTool::Request r);
    void handleButtonLeftClick(CaptureToolButton* b);
    void handleButtonRightClick(CaptureToolButton* b);
    void setDrawColor(const QColor& c);
    void onToolSizeChanged(int size);
    void schedulePersistToolSettings();
    void flushPersistToolSettings();
    void updateActiveLayer(int layer);
    void onMoveCaptureToolUp(int captureToolIndex);
    void onMoveCaptureToolDown(int captureToolIndex);
    void selectAll();
    void xywhTick();
    void onDisplayGridChanged(bool display);
    void onGridSizeChanged(int size);

    void startColorGrab();

public:
    void removeToolObject(int index = -1);
    void showxywh();
    // Runs the no-preview branch of updateTool() (the mouse-move path after
    // a tool is deactivated) and reports whether a stale preview footprint
    // was present and cleared. Public so tests can prove the ghost-clear
    // path fires instead of leaving the rect bookkeeping behind.
    bool clearStalePreviewForTest();
    // Audit (D2/R1): called by the GNOME clipboard watcher's lazy encode
    // when it fails, so the destructor emits captureFailed instead of
    // the success the workaround-suppressed branch would claim.
    void markClipboardWorkaroundFailed() { m_clipboardWorkaroundFailed = true; }
    // Test seams for the undo volume guard (audit F4): drive one commit
    // the way pushToolToStack() does, and read the retained-volume
    // estimate. Public like clearStalePreviewForTest()/dirtyRecomposeCount().
    void pushUndoStateForTest();
    qint64 undoRetainedVolumeForTest() const;

    // Blank border, in logical pixels, around a grid tile. Public so tests can
    // place a tile the same way drawGrid does.
    static int gridTileMargin(qreal scale);
    // Renders the grid dots for one selection. Public so tests can compare it
    // with a direct per-dot draw.
    static QImage renderGridTile(const QPointF& limit,
                                 qreal dpr,
                                 qreal scale,
                                 int gridSize,
                                 const QColor& color);

protected:
    void paintEvent(QPaintEvent* paintEvent) override;
    void mousePressEvent(QMouseEvent* mouseEvent) override;
    void mouseMoveEvent(QMouseEvent* mouseEvent) override;
    void mouseReleaseEvent(QMouseEvent* mouseEvent) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* keyEvent) override;
    void keyReleaseEvent(QKeyEvent* keyEvent) override;
    void wheelEvent(QWheelEvent* wheelEvent) override;
    void leaveEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* resizeEvent) override;
    void moveEvent(QMoveEvent* moveEvent) override;
    void showEvent(QShowEvent* showEvent) override;
    void changeEvent(QEvent* changeEvent) override;
    void closeEvent(QCloseEvent* event) override;
    // Live screen/DPI change during an open overlay: cancel the capture
    // instead of exporting from a stale geometry/DPR. See handleScreenChanged.
    void handleScreenChanged();
    void finishExport(const QPixmap& capture);

private:
    // True until the grab in the constructor succeeded: the stub has no
    // panel/selection/colorPicker/buttonHandler notifier and must swallow
    // every event/slot instead of dereferencing null members.
    bool captureFailed() const { return m_captureFailed; }
    void pushObjectsStateToUndoStack();
    // (Undo test seams and the retained-volume estimator live with
    // ModificationCommand; see the public section above.)
    void releaseActiveTool();
    void uncheckActiveTool();
    int selectToolItemAtPos(const QPoint& pos);
    void showColorPicker(const QPoint& pos);
    bool startDrawObjectTool(const QPoint& pos);
    QPointer<CaptureTool> activeToolObject();
    void initContext(bool fullscreen, const CaptureRequest& req);
    void initPanel();
    void initSelection();
    void initShortcuts();
    void initButtons();
    void initHelpMessage();
    void initQuitPrompt();
    void updateSizeIndicator();
    void updateCursor();
    void updateCursor(const QPoint& localPos);
    void setCursorIfChanged(const QCursor& newCursor);
    QRect xywhRepaintRect() const;
    void updateSelectionState();
    void updateTool(CaptureTool* tool);
    void updateLayersPanel();
    bool promptQuit();
    void pushToolToStack();
    void makeChild(QWidget* w);
    void restoreCircleCountState();

    QList<QShortcut*> newShortcut(const QKeySequence& key,
                                  QWidget* parent,
                                  const char* slot);
    void tagShortcut(QShortcut* shortcut);
    bool isShortcutInUse(const QKeySequence& key) const;
    void addFallbackShortcut(const QKeySequence& key,
                             const std::function<void()>& handler);
    void triggerToolButton(CaptureTool::Type type);
    bool isTextInputFocused() const;
    // Installed on each tagged QShortcut (see tagShortcut): drops its
    // activated() while a text input owns keyboard focus, so typing in the
    // text tool / side-panel editors never switches tools, except the
    // commit-current-tool shortcut which must still commit the editor.
    bool eventFilter(QObject* obj, QEvent* event) override;

    void setToolSize(int size);
    void selectWindowAt(const QPoint& pos);

    QRect extendedSelection() const;
    // Logical-px rect the xywh readout will occupy at the current selection
    // and painter font metrics. Empty when the readout is unavailable (no
    // selection widget yet). Lets showxywh() invalidate only the box instead
    // of blitting the whole desktop on every geometry change.
    QRect xywhBoxRectForSelection(qreal scale, const QFontMetrics& fm) const;
    QRect extendedRect(const QRect& r) const;
    QRect paddedUpdateRect(const QRect& r) const;
    void drawErrorMessage(const QString& msg, QPainter* painter);
    void drawInactiveRegion(QPainter* painter);
    // Composes all tools into m_context.screenshot. When `dirtyRect` is a
    // valid rect (physical px) covering exactly the region this call's
    // edit touches, and the previous screenshot is still the clean
    // composite of the outgoing object list, only that rect is recomposed;
    // otherwise the whole screenshot is rebuilt from origScreenshot.
    void drawToolsData(bool drawSelection = true,
                       const QRect& dirtyRect = QRect(),
                       bool bumpGeneration = true);
    // Flushes every layer tool's pending background effect work
    // synchronously and recomposes, so export never captures a
    // placeholder. Called from pixmap()/closeEvent paths via pixmap().
    void flushPendingEffects();
    // True when any layer tool still has a pending background-effect
    // compute (pixelate/invert watcher). Export polls these watchers
    // without blocking; while any poll reports pending, export defers
    // and re-polls on the next event-loop turn.
    bool hasPendingEffects() const;
    // Member-timer members of the async export poll (review D1/D2): the
    // poll cannot dangle a stack-captured std::function, and the timer is
    // owned by this widget so destruction stops it cleanly.
    void pollPendingEffects();
    // Audit D12: cancel a deferred action-tool press (clear the pending
    // tool + stop the poll). Called at every user-intent entry point
    // that supersedes the deferral: Esc (deleteToolWidgetOrClose),
    // Ctrl+Backspace (cancel), tool switch (setState), and uncheck.
    void cancelPendingActionTool();
    void drawGrid(QPainter& painter);
    void drawCrosshairLines(QPainter& painter);
    void updateCrosshairStrips(const QPoint& pos);
    static void drawGridDots(QPainter& painter,
                             const QPointF& limit,
                             qreal scale,
                             int gridSize,
                             const QColor& color);
    void updateMagnifierArea();
    void redrawFromLayer(int layer);
    void invalidateDragBase();
    void invalidateToolObjectsRegion();
    void drawObjectSelection();

    void processPixmapWithTool(QPixmap* pixmap, CaptureTool* tool);

    CaptureTool* activeButtonTool() const;
    CaptureTool::Type activeButtonToolType() const;

    QPoint snapToGrid(const QPoint& point) const;

    ////////////////////////////////////////
    // Class members

    // Context information
    CaptureContext m_context;
    // QPointer: QScreen objects are deleted when a monitor is removed.
    QPointer<QScreen> m_selectedScreen;

    // Main ui color
    QColor m_uiColor;
    // Secondary ui color
    QColor m_contrastUiColor;

    // Outside selection opacity
    int m_opacity;
    int m_toolSizeByKeyboard;

    // utility flags
    bool m_mouseIsClicked;
    bool m_captureDone;
    bool m_previewEnabled;
    bool m_adjustmentButtonPressed;
    bool m_configError;
    bool m_configErrorResolved;
    // Cached once: errorMessage() is constant and re-reading the config on
    // every paint (or constructing a temporary ConfigHandler) is unnecessary.
    QString m_configErrorMsg;

    // Snapshotted once in the constructor instead of re-read on every
    // selection move / paint.
    int m_showSelectionGeometry{ 0 };
    int m_showSelectionGeometryHideTime{ 0 };
    bool m_copyOnDoubleClick{ false };

#if !defined(DISABLE_UPDATE_CHECKER)
    UpdateNotificationWidget* m_updateNotificationWidget;
#endif
    quint64 m_lastMouseWheel;
    QPointer<CaptureToolButton> m_sizeIndButton;
    // Last pressed button
    QPointer<CaptureToolButton> m_activeButton;
    QPointer<CaptureTool> m_activeTool;
    bool m_activeToolIsMoved;
    QPointer<QWidget> m_toolWidget;
    QPointer<QMessageBox> m_quitPrompt;

    ButtonHandler* m_buttonHandler{ nullptr };
    UtilityPanel* m_panel{ nullptr };
    SidePanelWidget* m_sidePanel{ nullptr };
    ColorPicker* m_colorPicker{ nullptr };
    ConfigHandler m_config;
    NotifierBox* m_notifierBox{ nullptr };
    HoverEventFilter* m_eventFilter{ nullptr };
    QPointer<SelectionWidget> m_selection;
    MagnifierWidget* m_magnifier{ nullptr };
    QString m_helpMessage;

    SelectionWidget::SideType m_mouseOverHandle;

    QMap<CaptureTool::Type, CaptureTool*> m_tools;
    QMap<CaptureTool::Type, CaptureToolButton*> m_toolButtons;
    CaptureToolObjects m_captureToolObjects;
    CaptureToolObjects m_captureToolObjectsBackup;

    QPoint m_mousePressedPos;
    QPoint m_activeToolOffsetToMouseOnStart;

    // XYWH display position and timer
    bool m_xywhDisplay;
    QTimer m_xywhTimer;
    // Audit (P3): cached readout font metrics. Rebuilt here once from the
    // widget font and refreshed in paintEvent (the font can change), so
    // showxywh()/xywhRepaintRect() do not pay a QFontMetrics construction
    // on every selection geometry change during a drag.
    QFontMetrics m_xywhMetrics;
    // Linux: the fullscreen move-correction fires at most once (see
    // moveEvent) -- a compositor that never honours the request must not
    // be fought forever.
    bool m_positionCorrectionTried{ false };
    // Last painted xywh box (logical pixels); lets xywhTick repaint only
    // the box instead of the whole desktop (P2).
    QRect m_xywhBoxRect;
    // Union of every xywh box painted since the last tick; intermediate
    // boxes can sit outside the final one, so xywhTick repaints this
    // union to avoid ghost fragments (D4).
    QRect m_xywhPaintedRect;

    // Coalesces tool size/color persistence: wheel, slider and color-wheel
    // ticks emit at input rate, and writing QSettings on every tick stalls
    // the capture UI thread. The latest value is kept in memory and flushed
    // here (and on destruction, so fast captures still save them).
    QTimer m_persistTimer;
    bool m_persistSize{ false };
    bool m_persistColor{ false };
    // Tool each pending value belongs to, captured at schedule time: a
    // tool switch within the debounce window reloads size/color from
    // config, so the flush must not attribute the old value to the new tool.
    CaptureTool::Type m_persistSizeTool{ CaptureTool::NONE };
    CaptureTool::Type m_persistColorTool{ CaptureTool::NONE };
    int m_persistSizeValue{ 0 };
    QColor m_persistColorValue;

    QUndoStack m_undoStack;

    bool m_existingObjectIsChanged;

    // Audit: invalidated at the top of ~CaptureWidget() while m_context is
    // still alive, so the eyedropper/magnifier raw pixmap pointers never
    // dangle across the QObject-child destruction order.
    bool m_teardownInvalidated{ false };

    // For start moving after more than X offset
    QPoint m_startMovePos;
    bool m_startMove;

    // Grid
    bool m_displayGrid{ false };
    int m_gridSize{ 10 };
    bool m_showCrosshairLines{ false };
    QPoint m_crosshairPos;

    // Grid tile cache promotes only extents unchanged across consecutive
    // paints.
    CaptureGridTileCache m_gridTileCache;
    bool m_captureFailed{ false };

    // Composite of everything below the layer being dragged, reused across
    // mouse moves while that layer stays the same
    QPixmap m_dragBase;
    int m_dragBaseLayer{ -1 };
    QRect m_dragDirtyRect;

    // Screenshot cache key (QPixmap::cacheKey) the last drawToolsData()
    // composed into m_context.screenshot, 0 = unknown. Lets a pure layer
    // selection change skip the full-screen recompose: the object list is
    // unchanged, only the selection handles drawn on top move.
    quint64 m_composedScreenshotKey{ 0ULL };
    // Clean composite (no selection handles) + the bounds of the handles
    // drawn by the last drawToolsData(), so a pure selection switch can
    // restore that small area instead of recomposing the whole screenshot.
    QPixmap m_composedScreenshot;
    QRect m_lastSelectionRect;
    // Scratch buffer reused by drawToolsData(): the previous shares
    // (m_context.screenshot / m_composedScreenshot) are released before
    // painting, so it stays uniquely owned and recomposes copy from
    // origScreenshot into it instead of paying a fresh full-screen detach
    // on every call.
    QPixmap m_recomposeScratch;
    // Bounds of the union of the tool rects the last drawToolsData()
    // composed, expanded by kToolBoundsPadding on every side (tool-logical
    // px). A dirty-rect recompose may reuse the previous composite only
    // when it is intact: its own cache key still equals
    // m_cleanCompositeKey, recorded at recompose time BEFORE any handle
    // paint (m_composedScreenshotKey tracks the live, handle-painted
    // screenshot instead and is re-recorded on selection switches -- the
    // two must not be conflated, or the gate can never pass with a layer
    // selected), and the caller's clip (the committed tool's bounds padded
    // by 20 px, see paddedUpdateRect) is contained in these bounds, so
    // every pixel the edit touches was covered by the composite. The
    // padding must be at least the caller's 20 px, or a commit of a tool
    // inside the seed bounds would still be refused.
    static constexpr int kToolBoundsPadding = 20;
    QRect m_composedBounds;
    quint64 m_cleanCompositeKey{ 0ULL };
    // Test-visible count of dirty-rect recomposes taken in drawToolsData(),
    // so tests can prove the fast path executed instead of silently
    // falling back to a full recompose.
    int m_dirtyRecomposeCount{ 0 };

    // Area the magnifier was last drawn in, so its old position is cleared
    QRect m_magnifierArea;

    // Rectangles last covered by updateTool(), so the previous positions can
    // be cleared without a full repaint.
    QRect m_lastPreviewRect;
    QRect m_lastToolObjectRect;

    bool m_clipboardWorkaroundDone{ false };
    // Audit (D2/R1): set when the GNOME clipboard encode failed (the
    // null-pixmap immediate refusal or the compositor's lazy PNG fetch).
    // The destructor routes on it: a failed workaround must emit
    // captureFailed rather than suppressing it via
    // m_clipboardWorkaroundDone and claiming success.
    bool m_clipboardWorkaroundFailed{ false };
    // Audit R6: set once closeEvent() has exported the capture, so
    // ~CaptureWidget never runs exportCapture (and its modal save
    // dialog) from inside the destructor.
    bool m_captureExported{ false };
    // Async export: closeEvent hides the overlay and captures the pixmap,
    // PNG encoding and the save/copy dispatch finish here on the stack
    // while the widget stays alive (WA_DeleteOnClose only deletes it on a
    // delivered close, which cannot happen while hidden). True between
    // the closeEvent snapshot and finishExport() completion.
    bool m_exportInProgress{ false };
    // Owned by this widget; drives the non-blocking effect poll during
    // m_exportInProgress (review D1: no stack-captured recursive lambda
    // may outlive closeEvent). Stopped by the destructor's destruction of
    // the member; no manual cancel needed.
    QTimer m_exportPollTimer;
    // Audit (R2): deadline for the effect poll. Armed when the close
    // defers for pending effects; once 30 s elapse with effects still
    // pending, pollPendingEffects() flushes synchronously instead of
    // rescheduling forever (a wedged compute must not suppress every
    // later capture). m_exportPollExpired latches the one-time warning.
    QElapsedTimer m_exportPollStart;
    bool m_exportPollExpired{ false };
    // Audit: an exporting action tool whose pressed() was deferred
    // because effect computes were still pending (setState() polls
    // instead of blocking in flushPendingEffects()). Ran from
    // pollPendingEffects() once the effects land. QPointer: the button
    // tools are children of this widget, so a dead pointer reads null.
    QPointer<CaptureTool> m_pendingActionTool;
    // Set when the initial selection settled while the widget was not yet
    // visible (constructor pre-show emit): re-emit from showEvent so the
    // toolbar appears / ACCEPT_ON_SELECT fires after show.
    bool m_pendingPresetSettle{ false };
};
