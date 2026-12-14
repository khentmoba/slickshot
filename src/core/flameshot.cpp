// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "flameshot.h"
#include "core/flameshotdaemon.h"
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
#include "qhotkey.h"
#endif

#if defined(Q_OS_MACOS)
#include <QWindow>
#include <objc/message.h>

namespace {

constexpr long NSApplicationActivationPolicyRegular = 0;
constexpr long NSApplicationActivationPolicyAccessory = 1;

void setActivationPolicy(long policy)
{
    auto sharedApp = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend);
    auto setPolicy = reinterpret_cast<void (*)(id, SEL, long)>(objc_msgSend);
    id nsApp = sharedApp(reinterpret_cast<id>(objc_getClass("NSApplication")),
                         sel_registerName("sharedApplication"));
    setPolicy(nsApp, sel_registerName("setActivationPolicy:"), policy);
}

void setActivationPolicyRegular()
{
    setActivationPolicy(NSApplicationActivationPolicyRegular);
}

void setActivationPolicyAccessory()
{
    setActivationPolicy(NSApplicationActivationPolicyAccessory);
}

constexpr const char* visibleInDockProperty = "_visibleInDock";

// NSMainMenuWindowLevel (24) + 2: above the menu bar, its status items and
// the Dock, but below pop-up menus so Qt menus remain visible.
constexpr long captureWindowLevel = 26;

// Qt::WindowStaysOnTopHint maps to NSFloatingWindowLevel, which is below the
// menu bar and the Dock, so they would cover parts of the capture overlay.
void raiseAboveMenuBar(QWidget* widget)
{
    auto getWindow = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend);
    auto setLevel = reinterpret_cast<void (*)(id, SEL, long)>(objc_msgSend);
    auto nsView = reinterpret_cast<id>(widget->winId());
    id nsWindow = getWindow(nsView, sel_registerName("window"));
    if (nsWindow != nullptr) {
        setLevel(nsWindow, sel_registerName("setLevel:"), captureWindowLevel);
    }
}

} // namespace

#include <CoreGraphics/CoreGraphics.h>
#endif

#include "config/cacheutils.h"
#include "config/configresolver.h"
#include "config/configwindow.h"
#include "core/qguiappcurrentscreen.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"
#include "utils/geometryutils.h"
#include "utils/globalvalues.h"
#include "utils/screengrabber.h"
#include "utils/screenshotsaver.h"
#include "widgets/capture/capturewidget.h"
#include "widgets/capturelauncher.h"
#include "widgets/infowindow.h"
#include <memory>

#ifdef ENABLE_IMGUR
#include "tools/imgupload/imguploadermanager.h"
#include "tools/imgupload/storages/imguploaderbase.h"
#include "widgets/imguploaddialog.h"
#include "widgets/uploadhistory.h"
#endif

#include <QApplication>
#include <QBuffer>
#include <QDebug>
#include <QDesktopServices>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QScreen>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>
#if defined(Q_OS_WIN)
#include <fcntl.h>
#include <io.h>
#endif
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

namespace {

bool coversWholeScreen(const QRect& region)
{
    for (const QScreen* screen : QGuiApplication::screens()) {
        // getLastRegion() stores logical virtual-desktop coordinates.
        if (region.contains(screen->geometry().adjusted(1, 1, -1, -1))) {
            return true;
        }
    }
    return false;
}

// True when @p region overlaps any current screen. A last-region cached
// for a monitor that has since been removed (undocked laptop) overlaps
// nothing: reusing it would fail every instant capture (extract ->
// null -> captureFailed) until the cache is cleared by hand. Callers
// treat a disjoint rect as "no last region" and fall back to a full
// capture instead.
bool overlapsAnyScreen(const QRect& region)
{
    if (region.isEmpty()) {
        return false;
    }
    for (const QScreen* screen : QGuiApplication::screens()) {
        if (!region.intersected(screen->geometry()).isEmpty()) {
            return true;
        }
    }
    return false;
}

// Extracts @p region from a desktop pixmap. Windows composes monitors at
// physical sizes, so the region is built from per-monitor fragments:
// the bounding-box union of a cross-monitor region would include gap
// pixels belonging to no monitor (offset/stacked layouts).
QPixmap extractRegionFromDesktop(const QRect& region, const QPixmap& pixmap)
{
#if defined(Q_OS_WIN)
    QList<QRect> logicalScreens;
    QList<qreal> screenDprs;
    const QList<QScreen*> screens = QGuiApplication::screens();
    for (QScreen* screen : screens) {
        logicalScreens.append(screen->geometry());
        screenDprs.append(screen->devicePixelRatio());
    }
    // windowsScreenshot() composes each monitor at its physical size.
    const QList<QRect> parts = GeometryUtils::logicalToPhysicalDesktopParts(
      region,
      logicalScreens,
      ScreenGrabber::computePhysicalScreenRects(logicalScreens, screenDprs));
    return GeometryUtils::extractRegionFromDesktopPixmap(pixmap, parts);
#else
    // macOS and the Unix paths composite into one uniform-DPR pixmap.
    QRect desktopLogical;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktopLogical = desktopLogical.united(screen->geometry());
    }
    const QRect local =
      region.translated(-desktopLogical.topLeft())
        .intersected(
          QRect(0, 0, desktopLogical.width(), desktopLogical.height()));
    if (local.isEmpty()) {
        return {};
    }
    // `local` is already 0-based in pixmap space; it must NOT be translated
    // back, or a secondary monitor left of the primary crops outside the
    // pixmap. The caller copies directly from the returned rect. Per-axis
    // ratios (audit 5): a rotated/mixed-axis composite scales X and Y
    // differently, and a single qMax() ratio mis-crops it.
    const QSizeF xy =
      GeometryUtils::effectiveDesktopPixelRatioXY(pixmap, desktopLogical);
    const QRect crop(qRound(local.left() * xy.width()),
                     qRound(local.top() * xy.height()),
                     qRound(local.width() * xy.width()),
                     qRound(local.height() * xy.height()));
    if (crop.isEmpty()) {
        return {};
    }
    QPixmap result = pixmap.copy(crop);
    result.setDevicePixelRatio(pixmap.devicePixelRatio());
    return result;
#endif
}

} // namespace

#if defined(Q_OS_WIN)
#include <qt_windows.h>

namespace {
void forceForegroundWindow(QWidget* widget)
{
    if (!widget) {
        return;
    }
    widget->raise();
    widget->activateWindow();
    widget->setFocus(Qt::ActiveWindowFocusReason);

    HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    if (!hwnd) {
        return;
    }
    if (GetForegroundWindow() == hwnd || SetForegroundWindow(hwnd)) {
        SetActiveWindow(hwnd);
        SetFocus(hwnd);
        return;
    }

    HWND fgHwnd = GetForegroundWindow();
    DWORD fgThread = fgHwnd ? GetWindowThreadProcessId(fgHwnd, nullptr) : 0;
    DWORD curThread = GetCurrentThreadId();
    const BOOL attached = (fgThread && fgThread != curThread)
                            ? AttachThreadInput(curThread, fgThread, TRUE)
                            : FALSE;
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    SetFocus(hwnd);
    if (attached) {
        AttachThreadInput(curThread, fgThread, FALSE);
    }
}
} // namespace
#endif

Flameshot::Flameshot()
  : m_externalWidgetCount(0)
  , m_captureWindow(nullptr)
#if (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
  , m_HotkeyScreenshotCapture(nullptr)
  , m_HotkeyScreenshotCaptureInstant(nullptr)
  , m_HotkeyInstantDirect(nullptr)
#endif
#if (defined(Q_OS_MACOS) && ENABLE_IMGUR)
  , m_HotkeyScreenshotHistory(nullptr)
#endif
{
    QString StyleSheet = CaptureButton::globalStyleSheet();
    qApp->setStyleSheet(StyleSheet);

#if defined(Q_OS_MACOS)
    // Request Screen Recording permission via the proper CoreGraphics API
    if (!CGPreflightScreenCaptureAccess()) {
        CGRequestScreenCaptureAccess();
    }
#endif
#if (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    // Audit D1: go through the guard that populates the cached sequences.
    // A direct registerGlobalHotkeys() call here created every QHotkey
    // with empty sequences (the members were only filled by
    // registerGlobalHotkeysIfChanged on a later fileChanged), leaving the
    // startup hotkeys dead until the config file changed.
    registerGlobalHotkeysIfChanged();
    // Audit: the QHotkeys were created once in this constructor, so editing
    // the global screenshot hotkey in Settings saved the value but left the
    // old chord registered (and the new one dead) until restart. Re-register
    // whenever the config file changes.
    QObject::connect(ConfigHandler::getInstance(),
                     &ConfigHandler::fileChanged,
                     this,
                     [this]() { registerGlobalHotkeysIfChanged(); });
#endif
#if (defined(Q_OS_MACOS) && ENABLE_IMGUR)
    registerHistoryHotkey();
    QObject::connect(ConfigHandler::getInstance(),
                     &ConfigHandler::fileChanged,
                     this,
                     [this]() { registerHistoryHotkey(); });
#endif
}

#if (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
void Flameshot::registerGlobalHotkeysIfChanged()
{
    // Audit P3: fileChanged fires for every INI write, including debounced
    // tool-size/color persistence flushes. Tearing down and recreating all
    // three QHotkeys on every burst churns OS hotkey registration and
    // leaves a window where a press can be missed. Only re-register when
    // one of the three shortcut sequences actually changed.
    const QKeySequence screenshotSeq(
      ConfigHandler().shortcut("TAKE_SCREENSHOT"));
    const QKeySequence instantSeq(
      ConfigHandler().shortcut("TAKE_SCREENSHOT_INSTANT"));
    const QKeySequence directSeq(
      ConfigHandler().shortcut("TAKE_SCREENSHOT_NO_OVERLAY"));
    if (m_globalHotkeysInitialized &&
        screenshotSeq == m_registeredScreenshotSeq &&
        instantSeq == m_registeredInstantSeq &&
        directSeq == m_registeredDirectSeq) {
        return;
    }
    m_globalHotkeysInitialized = true;
    m_registeredScreenshotSeq = screenshotSeq;
    m_registeredInstantSeq = instantSeq;
    m_registeredDirectSeq = directSeq;
    registerGlobalHotkeys();
}

void Flameshot::registerGlobalHotkeys()
{
    delete m_HotkeyScreenshotCapture;
    m_HotkeyScreenshotCapture = nullptr;
    delete m_HotkeyScreenshotCaptureInstant;
    m_HotkeyScreenshotCaptureInstant = nullptr;
    delete m_HotkeyInstantDirect;
    m_HotkeyInstantDirect = nullptr;

    auto warnIfUnregistered = [](QHotkey* hotkey, const QString& name) {
        if (hotkey != nullptr && !hotkey->isRegistered()) {
            qWarning() << "Flameshot: global hotkey" << name
                       << "could not be registered (another app may own it)";
        }
    };

    m_HotkeyScreenshotCapture =
      new QHotkey(m_registeredScreenshotSeq, true, this);
    QObject::connect(m_HotkeyScreenshotCapture,
                     &QHotkey::activated,
                     qApp,
                     [this]() { gui(); });
    warnIfUnregistered(m_HotkeyScreenshotCapture,
                       QStringLiteral("TAKE_SCREENSHOT"));

    const QKeySequence& instantSeq = m_registeredInstantSeq;
    if (!instantSeq.isEmpty()) {
        m_HotkeyScreenshotCaptureInstant = new QHotkey(instantSeq, true, this);
        QObject::connect(m_HotkeyScreenshotCaptureInstant,
                         &QHotkey::activated,
                         qApp,
                         [this]() {
                             CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
                             req.addTask(CaptureRequest::COPY);
                             req.addTask(CaptureRequest::ACCEPT_ON_SELECT);
                             gui(req);
                         });
        warnIfUnregistered(m_HotkeyScreenshotCaptureInstant,
                           QStringLiteral("TAKE_SCREENSHOT_INSTANT"));
    }

    // No-overlay capture: grab the full desktop (or the last region) directly
    // and apply the export tasks without showing the editor.
    const QKeySequence& directSeq = m_registeredDirectSeq;
    if (!directSeq.isEmpty()) {
        m_HotkeyInstantDirect = new QHotkey(directSeq, true, this);
        QObject::connect(
          m_HotkeyInstantDirect, &QHotkey::activated, qApp, [this]() {
              CaptureRequest req(CaptureRequest::FULLSCREEN_MODE);
              req.addTask(CaptureRequest::COPY);
              if (ConfigHandler().instantCaptureSave()) {
                  req.addSaveTask();
              }
              instantCapture(req);
          });
        warnIfUnregistered(m_HotkeyInstantDirect,
                           QStringLiteral("TAKE_SCREENSHOT_NO_OVERLAY"));
    }
}
#endif

#if (defined(Q_OS_MACOS) && ENABLE_IMGUR)
void Flameshot::registerHistoryHotkey()
{
    // Audit P3: same guard as the global hotkeys -- a history-hotkey edit
    // is rare, but tool-size/color persistence writes must not churn it.
    const QKeySequence seq(ConfigHandler().shortcut("SCREENSHOT_HISTORY"));
    if (seq == m_registeredHistorySeq) {
        return;
    }
    m_registeredHistorySeq = seq;
    delete m_HotkeyScreenshotHistory;
    m_HotkeyScreenshotHistory = nullptr;
    m_HotkeyScreenshotHistory = new QHotkey(seq, true, this);
    QObject::connect(m_HotkeyScreenshotHistory,
                     &QHotkey::activated,
                     qApp,
                     [this]() { history(); });
    if (!m_HotkeyScreenshotHistory->isRegistered()) {
        qWarning() << "Flameshot: global hotkey SCREENSHOT_HISTORY could not "
                      "be registered (another app may own it)";
    }
}
#endif

Flameshot* Flameshot::instance()
{
    static Flameshot c;
    return &c;
}

bool Flameshot::beginCapture()
{
    if (m_captureInProgress) {
        return false;
    }
    m_captureInProgress = true;
    return true;
}

void Flameshot::endCapture()
{
    m_captureInProgress = false;
}

CaptureWidget* Flameshot::gui(const CaptureRequest& req)
{
    // Audit: a second hotkey while a capture (or the monitor-picker nested
    // loop) is already running must be ignored, never failed. Emitting
    // captureFailed here exits one-shot CLI underneath the picker the user
    // is looking at. m_guiOpening only covered the synchronous constructor
    // window; the pending flag covers the whole capture lifetime.
    if (!beginCapture()) {
        // Audit B1: the existing window is still the live capture; leave
        // the in-progress flag set (the guard below does not run here, so
        // a duplicate request must never clear it and let a concurrent
        // screen/full grab race this overlay) and bring a hidden window
        // back to the front rather than returning an invisible one.
        // Review D2: a hidden-but-alive window mid-async-export
        // (m_pendingExportOwner) must never be re-shown -- the user would
        // interact with a finished capture. Ignore the duplicate.
        if (m_captureWindow != nullptr && !m_captureWindow->isVisible() &&
            m_pendingExportOwner.isNull()) {
            m_captureWindow->show();
            m_captureWindow->raise();
            m_captureWindow->activateWindow();
        }
        return m_captureWindow;
    }
    // The macro below guarantees endCapture() on every exit path. Once the
    // window is open the flag is released again by the window's own
    // finished/destroyed connections (see below), because the capture
    // stays "in progress" while the user interacts with it.
    struct CaptureGuard
    {
        Flameshot* self = nullptr;
        bool released = false;
        ~CaptureGuard()
        {
            if (self != nullptr && !released) {
                self->endCapture();
            }
        }
    } guard{ this, false };

    // Audit D18: cache the verdict -- resolving twice re-enters the modal
    // after a rejection (the guard clears on return) and shows it again.
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        // Audit D13: a duplicate request during the outer modal resolver.
        // Silent-return like the beginCapture() duplicate path above: a
        // deferred captureFailed would exit one-shot CLI under the outer
        // capture the user is resolving.
        return nullptr;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1: same deferred emit as requestCapture, so a config
        // rejection here (e.g. during --delay) cannot hang one-shot CLI.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return nullptr;
    }

    CaptureRequest request = req;
    if (request.captureMode() == CaptureRequest::GRAPHICAL_MODE &&
        request.initialSelection().isNull() &&
        ConfigHandler().saveLastRegion()) {
        const QRect lastRegion = getLastRegion();
        // Stale-region guard (audit 6): a region cached on a since-removed
        // monitor intersects nothing; initSelection() would clamp it to an
        // empty selection and the overlay would open with no toolbar.
        // Drop the stale preset: the overlay opens with no selection (the
        // user drags one), instead of clamping to empty mid-preset.
        if (overlapsAnyScreen(lastRegion) &&
            (!ConfigHandler().ignoreWholeScreenLastRegion() ||
             !coversWholeScreen(lastRegion))) {
            request.setInitialSelection(lastRegion);
        }
    }

#if defined(Q_OS_MACOS)
    // This is required on MacOS because of Mission Control. If you'll switch to
    // another Desktop you cannot take a new screenshot from the tray, you have
    // to switch back to the Flameshot Desktop manually. It is not obvious and a
    // large number of users are confused and report a bug.
    // CaptureWidget has WA_DeleteOnClose, so close() deletes it; an explicit
    // delete afterwards would double-free.
    // Review D2: never close/null the window while its async export is
    // pending (m_pendingExportOwner) -- the completion callback owns its
    // close. beginCapture() above already refused the duplicate, so this
    // path is unreachable mid-export; the guard keeps it that way.
    if (m_captureWindow != nullptr && m_pendingExportOwner.isNull()) {
        m_captureWindow->close();
        m_captureWindow = nullptr;
    }
#endif

    if (nullptr == m_captureWindow) {
        if (m_guiOpening) {
            // A duplicate hotkey landed while the first capture is still
            // opening. Ignore it instead of failing: emitting captureFailed
            // would abort the in-progress capture the user actually wants
            // (in CLI mode it exits the process).
            return nullptr;
        }
        m_guiOpening = true;
        // A modal dialog (e.g. an in-progress save) means the user is
        // mid-task: never reject it. Ignore this duplicate activation
        // instead; beginCapture() above already guards a duplicate capture.
        if (qApp->activeModalWidget() != nullptr) {
            m_guiOpening = false;
            return nullptr;
        }

        m_captureWindow = new CaptureWidget(request);
        m_guiOpening = false;
        // QPointer: if the constructor failed and the window was deleted,
        // the member reads null here instead of dangling.
        if (!m_captureWindow || !m_captureWindow->isCaptureValid()) {
            delete m_captureWindow;
            m_captureWindow = nullptr;
            emit captureFailed();
            return nullptr;
        }

#ifdef Q_OS_WIN
        m_captureWindow->show();
        forceForegroundWindow(m_captureWindow);
#elif defined(Q_OS_MACOS)
        if (ConfigHandler().useNativeFullscreen()) {
            m_captureWindow->showFullScreen();
        } else {
            m_captureWindow->show();
            raiseAboveMenuBar(m_captureWindow);
        }
        m_captureWindow->activateWindow();
        m_captureWindow->raise();
#else
        m_captureWindow->showFullScreen();
//        m_captureWindow->show(); // For CaptureWidget Debugging under Linux
#endif
#if !defined(DISABLE_UPDATE_CHECKER)
        if (FlameshotDaemon::instance()) {
            FlameshotDaemon::instance()->showUpdateNotificationIfAvailable(
              m_captureWindow);
        }
#endif
        // The capture stays in progress while the window is open; release
        // the flag when the window is destroyed (WA_DeleteOnClose makes
        // destruction follow every close) so the next hotkey starts fresh.
        guard.released = true;
        connect(m_captureWindow, &QObject::destroyed, this, [this]() {
            endCapture();
        });
        return m_captureWindow;
    } else {
        // A capture window is already open (duplicate hotkey/request). Hand
        // back the live window instead of failing: captureFailed would exit
        // CLI mode and kill the capture the user is looking at. Keep the
        // guard released: the window's destroyed connection owns the flag
        // now, so the CaptureGuard must not clear it underneath the live
        // overlay. If it was hidden (REQ_HIDE_GUI), show it again.
        guard.released = true;
        if (!m_captureWindow->isVisible()) {
            m_captureWindow->show();
            m_captureWindow->raise();
            m_captureWindow->activateWindow();
        }
        return m_captureWindow;
    }
}

void Flameshot::screen(CaptureRequest req, const int screenNumber)
{
    // Same re-entrancy guard as gui(): a duplicate request while a capture
    // (or the nested monitor-picker loop) is running is ignored instead of
    // racing the in-progress grab and failing it.
    if (!beginCapture()) {
        return;
    }
    // Audit (B2): same released-flag guard as gui(). A PNG export with a
    // null owner defers: the encode runs on the pool and captureTaken/
    // captureFailed land from the completion callback, after this
    // function returns -- the guard must stay claimed until then (see
    // deferNullOwnerRelease()).
    struct CaptureGuard
    {
        Flameshot* self = nullptr;
        bool released = false;
        ~CaptureGuard()
        {
            if (self != nullptr && !released) {
                self->endCapture();
            }
        }
    } guard{ this, false };

    // Audit D18: cache the verdict (see gui()).
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1: deferred emit so one-shot CLI exits instead of hanging.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    bool ok = false;
    QPixmap p;
    QRect geometry;

    if (screenNumber < 0) {
        ScreenGrabber grabber;
        // Resolve the "-1" sentinel (documented default: screen containing
        // the cursor, main.cpp) to the cursor screen's index and pass it
        // as the pre-selected monitor. grabEntireDesktop() without one
        // drops into the interactive monitor picker whenever
        // captureActiveMonitor is false (the non-Windows default), so a
        // scripted `screen -c` without -n blocked in a GUI picker for up
        // to 60 s on Linux. Reuse the screens list grabEntireDesktop
        // indexes, so the index matches its own validation. When the
        // cursor screen cannot be determined, -1 keeps the old behavior
        // (picker/active-monitor resolution).
        int cursorMonitor = -1;
        if (QScreen* cursorScreen = QGuiAppCurrentScreen().currentScreen()) {
            cursorMonitor = QGuiApplication::screens().indexOf(cursorScreen);
        }
        p = grabber.grabEntireDesktop(ok, cursorMonitor);
        if (ok) {
            QScreen* selectedScreen = grabber.getSelectedScreen();
            if (selectedScreen) {
                // Reuse the one grabber instead of constructing throwaway
                // ScreenGrabbers, each of which re-runs the global
                // QImageReader allocation-limit bump in its constructor.
                geometry = grabber.screenGeometry(selectedScreen);
            } else {
                ok = false;
            }
        }
    } else if (screenNumber >= qApp->screens().count()) {
        AbstractLogger() << QObject::tr(
          "Requested screen exceeds screen count");
        ok = false;
    } else {
        // Specific screen number provided - use grabScreen to bypass selector
        QScreen* screen = qApp->screens()[screenNumber];
        ScreenGrabber grabber;
        p = grabber.grabScreen(screen, ok);
        if (ok) {
            geometry = grabber.screenGeometry(screen);
        }
    }

    if (ok) {
        QRect selection = geometry;
        const QRect requested = req.initialSelection();
        if (!requested.isNull()) {
            const GeometryUtils::RegionMapping mapping =
              GeometryUtils::mapRegionToScreen(requested, geometry, p);
            if (mapping.valid) {
                selection = mapping.globalLogical;
                p = p.copy(mapping.localPixmap);
            } else {
                ok = false;
            }
        }
        if (ok) {
            if (req.tasks() & CaptureRequest::PIN) {
                req.addPinTask(selection);
            }
            exportCapture(p, selection, req, &guard.released);
            return;
        }
    }
    emit captureFailed();
}

void Flameshot::full(const CaptureRequest& req)
{
    if (!beginCapture()) {
        return;
    }
    // Audit (B2): released-flag guard (see screen()).
    struct CaptureGuard
    {
        Flameshot* self = nullptr;
        bool released = false;
        ~CaptureGuard()
        {
            if (self != nullptr && !released) {
                self->endCapture();
            }
        }
    } guard{ this, false };

    // Audit D18: cache the verdict (see gui()).
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1: deferred emit so one-shot CLI exits instead of hanging.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    bool ok = true;
    QPixmap p;
    // Audit: a launcher "Full Screen" request carries the Monitor picker
    // choice in the request, but full() grabbed the whole desktop and
    // ignored it. Honor an in-range selection by grabbing that screen
    // only; fall back to the full-desktop grab when the request names no
    // monitor or the index is out of range (monitor unplugged since).
    const int selectedMonitor = req.selectedMonitor();
    if (req.hasSelectedMonitor() && selectedMonitor >= 0 &&
        selectedMonitor < QGuiApplication::screens().size()) {
        ScreenGrabber grabber;
        QScreen* screen = QGuiApplication::screens().at(selectedMonitor);
        p = grabber.grabScreen(screen, ok);
    } else {
        p = ScreenGrabber().grabFullDesktop(ok);
    }
    if (ok) {
        QRect selection; // `flameshot full` does not support region selection
        exportCapture(p, selection, req, &guard.released);
    } else {
        emit captureFailed();
    }
}

void Flameshot::instantCapture(const CaptureRequest& req)
{
    if (!beginCapture()) {
        return;
    }
    // Audit (B2): released-flag guard (see screen()).
    struct CaptureGuard
    {
        Flameshot* self = nullptr;
        bool released = false;
        ~CaptureGuard()
        {
            if (self != nullptr && !released) {
                self->endCapture();
            }
        }
    } guard{ this, false };

    // Audit D18: cache the verdict (see gui()).
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1: deferred emit so one-shot CLI exits instead of hanging.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    bool ok = false;
    QPixmap capture = ScreenGrabber().grabFullDesktop(ok);
    if (!ok || capture.isNull()) {
        emit captureFailed();
        return;
    }

    QRect selection;
    if (ConfigHandler().instantCaptureUseLastRegion()) {
        const QRect lastRegion = getLastRegion();
        // Stale-region guard (audit 6): a cached region on a removed
        // monitor extracts to null and failed EVERY instant capture until
        // the cache was cleared by hand. Disjoint regions degrade to a
        // full capture; a null extract on an overlapping region still
        // fails loudly (real grab failure, not staleness).
        if (!lastRegion.isNull() && overlapsAnyScreen(lastRegion) &&
            (!ConfigHandler().ignoreWholeScreenLastRegion() ||
             !coversWholeScreen(lastRegion))) {
            QPixmap regionCapture =
              extractRegionFromDesktop(lastRegion, capture);
            if (regionCapture.isNull()) {
                emit captureFailed();
                return;
            }
            capture = regionCapture;
            selection = lastRegion;
        }
    }

    exportCapture(capture, selection, req, &guard.released);
}

void Flameshot::launcher()
{
    // Audit D18: cache the verdict (see gui()).
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1 class: never silent-return on config rejection.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    if (m_launcherWindow == nullptr) {
        m_launcherWindow = new CaptureLauncher();
    }
    m_launcherWindow->show();
#if defined(Q_OS_MACOS)
    showDockIcon(m_launcherWindow);
#endif
}

void Flameshot::config()
{
    // Audit D18: cache the verdict (see gui()).
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // Review N1 class: never silent-return on config rejection.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    if (m_configWindow == nullptr) {
        m_configWindow = new ConfigWindow();
        m_configWindow->show();
        // Call show() first, otherwise the correct geometry cannot be fetched
        // for fitting and centering the window on the screen
        if (QScreen* currentScreen = QGuiAppCurrentScreen().currentScreen()) {
            m_configWindow->fitToScreen(currentScreen->availableGeometry());
            QRect position = m_configWindow->frameGeometry();
            position.moveCenter(currentScreen->availableGeometry().center());
            m_configWindow->move(position.topLeft());
        }
#if defined(Q_OS_MACOS)
        showDockIcon(m_configWindow);
#endif
    } else {
        // The window may exist but be hidden or minimized; re-show it like
        // launcher() does instead of appearing to do nothing.
        m_configWindow->show();
        m_configWindow->raise();
        m_configWindow->activateWindow();
#if defined(Q_OS_MACOS)
        showDockIcon(m_configWindow);
#endif
    }
}

void Flameshot::info()
{
    if (m_infoWindow == nullptr) {
        m_infoWindow = new InfoWindow();
#if defined(Q_OS_MACOS)
        showDockIcon(m_infoWindow);
#endif
    } else {
        // The ctor shows the window once; re-show on later calls so a
        // hidden/minimized Info window is not a dead tray action.
        m_infoWindow->show();
        m_infoWindow->raise();
        m_infoWindow->activateWindow();
#if defined(Q_OS_MACOS)
        showDockIcon(m_infoWindow);
#endif
    }
}

#ifdef ENABLE_IMGUR
void Flameshot::history()
{
    static UploadHistory* historyWidget = nullptr;
    if (historyWidget == nullptr) {
        historyWidget = new UploadHistory;
        historyWidget->loadHistory();
        connect(historyWidget, &QObject::destroyed, this, []() {
            historyWidget = nullptr;
        });
    }

    historyWidget->show();
    // Call show() first, otherwise the correct geometry cannot be fetched
    // for centering the window on the screen
    if (QScreen* currentScreen = QGuiAppCurrentScreen().currentScreen()) {
        QRect position = historyWidget->frameGeometry();
        position.moveCenter(currentScreen->availableGeometry().center());
        historyWidget->move(position.topLeft());
    }

#if defined(Q_OS_MACOS)
    showDockIcon(historyWidget);
#endif
}
#endif

#if defined(Q_OS_MACOS)
void Flameshot::onWindowVisibilityChanged(QWindow::Visibility newVisibility)
{
    auto* qw = qobject_cast<QWindow*>(sender());
    if (!qw) {
        return;
    }

    if (newVisibility == QWindow::Hidden) {
        qw->setProperty(visibleInDockProperty, false);
        --m_dockIconVisibleCount;
        if (m_dockIconVisibleCount == 0) {
            setActivationPolicyAccessory();
        }
    } else {
        bool windowTrackedInDock = qw->property(visibleInDockProperty).toBool();
        if (!windowTrackedInDock) {
            qw->setProperty(visibleInDockProperty, true);
            ++m_dockIconVisibleCount;
            setActivationPolicyRegular();
        }
    }
}

void Flameshot::showDockIcon(QWidget* w)
{
    QWindow* qw = w->windowHandle();
    if (!qw) {
        return;
    }

    connect(qw,
            &QWindow::visibilityChanged,
            this,
            &Flameshot::onWindowVisibilityChanged);
}
#endif

void Flameshot::openSavePath()
{
    QString savePath = ConfigHandler().savePath();
    if (!savePath.isEmpty() && QFileInfo(savePath).isDir()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(savePath));
    }
}

QVersionNumber Flameshot::getVersion()
{
    return QVersionNumber::fromString(
      GlobalValues::versionNumberString(QStringLiteral(APP_VERSION)));
}

void Flameshot::setOrigin(Origin origin)
{
    m_origin = origin;
}

Flameshot::Origin Flameshot::origin()
{
    return m_origin;
}

/**
 * @brief Prompt the user to resolve config errors if necessary.
 * @return Whether errors were resolved.
 */
Flameshot::ConfigResolution Flameshot::resolveAnyConfigErrors()
{
    // Audit B3/D5/D13: the modal exec() below pumps events; a second
    // hotkey arriving during the nested loop reaches here before
    // m_captureInProgress is set by gui/screen/full (that flag is claimed
    // inside those entry points, after this resolver, and requestCapture()
    // enters the resolver before claiming either flag). Never stack a
    // second resolver on top of the first, and never pretend the nested
    // duplicate resolved: return Duplicate so callers silent-return
    // (duplicate suppression, exactly like beginCapture()) instead of
    // either proceeding over the modal or emitting a deferred
    // captureFailed that exits one-shot CLI under the outer capture.
    static bool resolvingConfig = false;
    if (resolvingConfig) {
        return ConfigResolution::Duplicate;
    }
    struct ResolvingGuard
    {
        bool& flag;
        ~ResolvingGuard() { flag = false; }
    } resolvingGuard{ resolvingConfig };
    resolvingConfig = true;

    // shared_ptr<bool>: the lambdas outlive this frame only while exec() runs,
    // and a late fileChanged -> populate() -> accept() must not write through
    // a dangling stack reference after we return.
    auto resolved = std::make_shared<bool>(true);
    if (ConfigHandler::hasUnresolvedConfigErrors()) {
        auto* resolver = new ConfigResolver();
        QObject::connect(resolver,
                         &ConfigResolver::rejected,
                         this,
                         [resolved]() { *resolved = false; });
        QObject::connect(resolver,
                         &ConfigResolver::accepted,
                         this,
                         [resolved]() { *resolved = true; });
        resolver->exec();
        delete resolver;
        // Flush only non-user events: a plain processEvents() here also
        // delivered queued mouse/key input before gui() claimed the
        // capture, one refactor away from a re-entrancy bug. The
        // ExcludeUserInputEvents flush still drains a late fileChanged.
        qApp->processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    return *resolved ? ConfigResolution::Resolved : ConfigResolution::Rejected;
}

void Flameshot::requestCapture(const CaptureRequest& request)
{
    // Audit D3: gate at the dispatch point too. A duplicate queued
    // request must not open the modal config resolver (or dispatch a
    // second grab) over an in-progress capture / monitor picker; the
    // per-mode guards in gui/screen/full/instantCapture remain as the
    // second line. Return quietly without captureFailed, exactly like
    // the gui() duplicate path, so one-shot CLI cannot exit underneath
    // the capture the user is looking at.
    if (m_captureInProgress || m_delayedCapturePending) {
        return;
    }
    const ConfigResolution resolution = resolveAnyConfigErrors();
    if (resolution == ConfigResolution::Duplicate) {
        // Audit D13: nested duplicate during the outer modal resolver.
        // Silent-return (like the guard above): a deferred captureFailed
        // here would exit one-shot CLI under the outer capture.
        return;
    }
    if (resolution == ConfigResolution::Rejected) {
        // One-shot CLI connects captureFailed only after requestCapture()
        // returns (main.cpp), so a synchronous emit here would be lost and
        // the process would hang in exec(). Defer past the connect; the
        // zero-timer also stays harmless for daemon/launcher origins.
        QTimer::singleShot(0, this, [this]() { emit captureFailed(); });
        return;
    }

    switch (request.captureMode()) {
        case CaptureRequest::FULLSCREEN_MODE:
            if (request.delay() == 0) {
                QMetaObject::invokeMethod(
                  qApp,
                  [this, request]() { full(request); },
                  Qt::QueuedConnection);
            } else {
                // Audit B3: hold the pending flag across the delay window
                // so a second delayed request cannot schedule a twin grab;
                // the delayed entry point clears it.
                m_delayedCapturePending = true;
                QTimer::singleShot(request.delay(), this, [this, request]() {
                    m_delayedCapturePending = false;
                    full(request);
                });
            }
            break;
        case CaptureRequest::SCREEN_MODE: {
            const int number = request.data().toInt();
            if (request.delay() == 0) {
                QMetaObject::invokeMethod(
                  qApp,
                  [this, request, number]() { screen(request, number); },
                  Qt::QueuedConnection);
            } else {
                m_delayedCapturePending = true;
                QTimer::singleShot(
                  request.delay(), this, [this, request, number]() {
                      m_delayedCapturePending = false;
                      screen(request, number);
                  });
            }
            break;
        }
        case CaptureRequest::GRAPHICAL_MODE: {
            if (request.delay() == 0) {
                QMetaObject::invokeMethod(
                  qApp,
                  [this, request]() { gui(request); },
                  Qt::QueuedConnection);
            } else {
                m_delayedCapturePending = true;
                QTimer::singleShot(request.delay(), this, [this, request]() {
                    m_delayedCapturePending = false;
                    gui(request);
                });
            }
            break;
        }
        default:
            emit captureFailed();
            break;
    }
}

void Flameshot::exportCaptureWithPng(const QPixmap& capture,
                                     const QByteArray& pngBytes,
                                     const QRect& selection,
                                     const CaptureRequest& req)
{
    exportCaptureWithPngImpl(
      capture, pngBytes, selection, req, nullptr, nullptr);
}

void Flameshot::markPendingExport(QWidget* widget)
{
    m_pendingExportOwner = widget;
}

void Flameshot::exportCaptureWithPng(const QPixmap& capture,
                                     const QByteArray& pngBytes,
                                     const QRect& selection,
                                     const CaptureRequest& req,
                                     QWidget* owner)
{
    exportCaptureWithPngImpl(capture, pngBytes, selection, req, owner, nullptr);
}

void Flameshot::exportCaptureWithPngImpl(const QPixmap& capture,
                                         const QByteArray& pngBytes,
                                         const QRect& selection,
                                         const CaptureRequest& req,
                                         QWidget* owner,
                                         bool* deferredToCaller)
{
    using CR = CaptureRequest;
    if (capture.isNull()) {
        AbstractLogger::error()
          << QObject::tr("Capture is empty; nothing to export.");
        emit captureFailed();
        // Review D16: same cleanup as the success exits -- a stale
        // pending flag (set by the effect-poll deferral) would keep the
        // hidden widget alive forever and suppress every later capture.
        if (m_pendingExportOwner == owner) {
            m_pendingExportOwner = nullptr;
        }
        if (owner) {
            owner->setAttribute(Qt::WA_DeleteOnClose, true);
            owner->close();
        }
        return;
    }
    const int tasks = req.tasks();
    // Audit (M3): the pool-deferred encode covers JPEG too -- a .jpg path
    // save or a JPEG clipboard copy used to encode synchronously on the
    // GUI thread at completion (~50-150 ms at 4K, freezing the exit path).
    // The deferred format is the one the dispatch will consume: raw is
    // always PNG; a path save follows the path's extension (falling back
    // to the configured extension when there is none); a JPEG clipboard
    // follows the useJpgForClipboard setting. Save-after-copy without a
    // path task saves through the configured extension, so it stays PNG
    // unless that extension is JPEG.
    QString deferredFormat = QStringLiteral("PNG");
    int deferredQuality = -1;
    if (!(tasks & CR::PRINT_RAW)) {
        const QString path = req.path();
        if ((tasks & CR::SAVE) && !path.isEmpty()) {
            const QString suffix = QFileInfo(path).suffix().toLower();
            if (suffix == QLatin1String("jpg") ||
                suffix == QLatin1String("jpeg")) {
                deferredFormat = QStringLiteral("JPEG");
                deferredQuality = ConfigHandler().jpegQuality();
            } else if (suffix != QLatin1String("png")) {
                // Unsupported/other extension: the saver rejects or falls
                // back to the configured format; keep PNG deferral only
                // for an empty suffix (configured format may be JPEG).
                if (!suffix.isEmpty()) {
                    deferredFormat.clear();
                } else {
                    const QString configured =
                      ConfigHandler().saveAsFileExtension().toLower();
                    if (configured == QLatin1String("jpg") ||
                        configured == QLatin1String("jpeg")) {
                        deferredFormat = QStringLiteral("JPEG");
                        deferredQuality = ConfigHandler().jpegQuality();
                    }
                }
            }
        } else if ((tasks & CR::COPY) && ConfigHandler().useJpgForClipboard()) {
            deferredFormat = QStringLiteral("JPEG");
            deferredQuality = ConfigHandler().jpegQuality();
        } else if ((tasks & CR::COPY) && ConfigHandler().saveAfterCopy()) {
            const QString configured =
              ConfigHandler().saveAsFileExtension().toLower();
            if (configured == QLatin1String("jpg") ||
                configured == QLatin1String("jpeg")) {
                deferredFormat = QStringLiteral("JPEG");
                deferredQuality = ConfigHandler().jpegQuality();
            }
        }
    }
    const bool wantBytes =
      (tasks & CR::PRINT_RAW) ||
      ((tasks & CR::SAVE) &&
       (req.path().isEmpty() ||
        req.path().endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) ||
        req.path().endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive) ||
        req.path().endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive))) ||
      ((tasks & CR::COPY) && (ConfigHandler().saveAfterCopy() ||
                              ConfigHandler().useJpgForClipboard()));
    if (wantBytes && pngBytes.isEmpty() && !deferredFormat.isEmpty()) {
        // Encode off the GUI thread: a 4K@200% PNG is hundreds of ms,
        // and exportCapture() runs inside CaptureWidget::closeEvent
        // before the frozen overlay hides. The pixmap is held by value
        // in the pool task; the watcher (child of this) delivers the
        // completion on the GUI thread, then the full dispatch runs.
        // Review D3: when @p owner is the capture widget, keep it alive
        // (hidden, delete-on-close detached) until the encode lands so
        // beginCapture is not released mid-export and no second capture
        // can start under the late completion; close it from the
        // callback. A null owner (screen/full/instant) was previously
        // assumed covered by those callers' CaptureGuard -- it was not:
        // the guard is a stack object destroyed when the entry point
        // returns, which clears m_captureInProgress the moment the
        // encode is merely scheduled (audit B2). The out-param now
        // reports the deferral so the caller keeps its guard flag set,
        // and the completion callback releases it after dispatch.
        auto* watcher = new QFutureWatcher<QByteArray>(this);
        const QPointer<QWidget> ownerGuard(owner);
        // Audit (P1): hide the owner and claim the pending flag BEFORE
        // the full-image toImage() conversion below, so the frozen
        // overlay disappears immediately instead of staying visible
        // through a ~10-30 ms (4K) GUI-thread readback. toImage()
        // itself stays on the GUI thread (QPixmap is not thread-safe).
        if (owner) {
            owner->setAttribute(Qt::WA_DeleteOnClose, false);
            owner->hide();
            m_pendingExportOwner = owner;
        }
        // Audit (D3): capture the release ownership at schedule time.
        // The completion callback releases the flag only when this call
        // actually deferred to a caller guard -- legacy null-owner
        // entries (deferredToCaller == nullptr) own their guard
        // themselves, and an unguarded endCapture() there could clear a
        // flag a newer capture has since reclaimed.
        const bool ownsRelease = deferredToCaller != nullptr;
        if (ownsRelease) {
            *deferredToCaller = true;
        }
        const QImage image = capture.toImage();
        const auto finish =
          [this, capture, selection, req, watcher, ownerGuard, ownsRelease]() {
              const QByteArray encoded = watcher->result();
              watcher->deleteLater();
              // Review D11: clear the pending flag only AFTER dispatch and
              // only if it is still THIS callback's owner. exportCapture()
              // may pump a modal save dialog; during it, a duplicate gui()
              // must still see the owner as pending (no re-show/close).
              exportCapture(capture, selection, req, encoded);
              if (m_pendingExportOwner == ownerGuard) {
                  m_pendingExportOwner = nullptr;
              }
              if (ownerGuard) {
                  ownerGuard->setAttribute(Qt::WA_DeleteOnClose, true);
                  ownerGuard->close();
              } else if (ownsRelease) {
                  // Audit (B2/D3): null owner that deferred to a caller
                  // guard -- release the capture flag the guard held
                  // open for this async window. exportCapture() above
                  // already emitted captureTaken/captureFailed, so
                  // one-shot CLI waiters are released before the flag
                  // clears. Legacy null-owner entries never reach here.
                  endCapture();
              }
          };
        connect(watcher, &QFutureWatcher<QByteArray>::finished, this, finish);
        // Audit (M3): encode the deferred format (PNG, or JPEG with the
        // configured quality) on the pool so the dispatch below can reuse
        // the bytes for the file save / clipboard instead of a second
        // synchronous encode on the GUI thread.
        watcher->setFuture(
          QtConcurrent::run([image,
                             format = deferredFormat.toLatin1(),
                             quality = deferredQuality]() {
              QByteArray encoded;
              QBuffer buffer(&encoded);
              const bool ok =
                buffer.open(QIODevice::WriteOnly) &&
                (quality >= 0 ? image.save(&buffer, format.constData(), quality)
                              : image.save(&buffer, format.constData()));
              return ok ? encoded : QByteArray();
          }));
        return;
    }
    exportCapture(capture, selection, req, pngBytes);
    if (m_pendingExportOwner == owner) {
        m_pendingExportOwner = nullptr;
    }
    if (owner) {
        // Immediate dispatch: no pending encode, nothing to keep alive.
        owner->close();
    }
}

void Flameshot::exportCapture(const QPixmap& capture,
                              const QRect& selection,
                              const CaptureRequest& req)
{
    exportCaptureWithPng(capture, {}, selection, req);
}

void Flameshot::exportCapture(const QPixmap& capture,
                              const QRect& selection,
                              const CaptureRequest& req,
                              bool* guardReleased)
{
    // Audit (B2): null-owner entry points (screen/full/instant) pass their
    // CaptureGuard's released flag so a deferred pool encode keeps the
    // capture-in-progress claim until the completion dispatch.
    if (guardReleased != nullptr) {
        exportCaptureWithPngImpl(
          capture, {}, selection, req, nullptr, guardReleased);
    } else {
        exportCaptureWithPng(capture, {}, selection, req);
    }
}

void Flameshot::exportCapture(const QPixmap& capture,
                              const QRect& selection,
                              const CaptureRequest& req,
                              const QByteArray& preencodedPng,
                              const QByteArray& encodedFormat)
{
    // Audit: the format is sniffed from the bytes in the dispatch below
    // (never trusted from a claimed label), so @p encodedFormat is
    // informational only -- a caller-supplied PNG can never be
    // mislabeled as JPEG here.
    Q_UNUSED(encodedFormat)
    exportCapture(capture, selection, req, preencodedPng);
}

void Flameshot::exportCapture(const QPixmap& capture,
                              const QRect& selection,
                              const CaptureRequest& req,
                              const QByteArray& preencodedPng)
{
    using CR = CaptureRequest;
    int tasks = req.tasks(), mode = req.captureMode();
    QString path = req.path();

    // A null capture (e.g. selectedScreenshotArea() found the selection
    // empty after clipping) can satisfy no task: pinning it would show an
    // empty window and emitting captureTaken would report a false success.
    if (capture.isNull()) {
        AbstractLogger::error()
          << QObject::tr("Capture is empty; nothing to export.");
        emit captureFailed();
        return;
    }

    // The help text promises geometry output is suppressed when raw is set.
    if ((tasks & CR::PRINT_GEOMETRY) && !(tasks & CR::PRINT_RAW)) {
        // Negative-origin monitors print a signed coordinate ("WxH-X-Y") so
        // the output matches the documented format instead of "WxH+-1920+100".
        const QString xText =
          selection.x() < 0
            ? QString::number(selection.x())
            : QStringLiteral("+") + QString::number(selection.x());
        const QString yText =
          selection.y() < 0
            ? QString::number(selection.y())
            : QStringLiteral("+") + QString::number(selection.y());
        QTextStream(stdout) << selection.width() << "x" << selection.height()
                            << xText << yText << "\n";
    }

    // Encode once: the deferred bytes (PNG for raw, or the pool-encoded
    // PNG/JPEG for a file save / clipboard copy) are reused by the file
    // save and the save-after-copy tail instead of a second (and third)
    // full-image encode on the completion path. The raw task always needs
    // PNG specifically; when the pool encoded JPEG for a path save, the
    // raw task falls back to its own PNG encode below.
    // Callers via exportCaptureWithPng() arrive with the encode already
    // done on the thread pool (preencodedPng); a direct exportCapture()
    // caller encodes here as before.
    // Audit (D6/D7): the pooled bytes may be PNG or JPEG (deferred format
    // follows the task mix), never trust the claimed format -- sniff the
    // magic bytes at every reuse site below, like the saver does. The
    // pooled snapshot is immutable: ensurePngBytes() below may replace
    // pngBytes with a fresh PNG encode, so JPEG reuse must read the
    // snapshot, never flags describing a buffer that may have been
    // rewritten (that discarded the pool JPEG and paid a synchronous
    // double encode for .jpg saves -- the freeze M3 targeted).
    // Reference, not a copy: preencodedPng outlives this dispatch and is
    // never mutated here (the copy clang-tidy flagged was pure refcount
    // churn; the reference still pins the immutable pooled bytes).
    const QByteArray& pooledBytes = preencodedPng;
    const bool pooledIsPng = pooledBytes.startsWith("\x89PNG");
    const bool pooledIsJpeg = pooledBytes.startsWith("\xFF\xD8\xFF");
    QByteArray pngBytes = pooledBytes;
    const bool wantBytes =
      (tasks & CR::PRINT_RAW) ||
      ((tasks & CR::SAVE) &&
       (req.path().isEmpty() ||
        path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) ||
        path.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive) ||
        path.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive))) ||
      ((tasks & CR::COPY) && (ConfigHandler().saveAfterCopy() ||
                              ConfigHandler().useJpgForClipboard()));
    const auto ensurePngBytes = [&]() -> bool {
        // Audit (D6/D9): pooled JPEG must never satisfy a PNG need (raw
        // output above all) -- re-encode PNG when the pool delivered JPEG.
        // Sniff the CURRENT buffer, not the pooled snapshot: a second
        // ensure after this one rewrote pngBytes must not discard the PNG
        // it just encoded (raw+dialog case).
        if (pngBytes.startsWith("\x89PNG")) {
            return true;
        }
        pngBytes.clear();
        QBuffer buffer(&pngBytes);
        if (!buffer.open(QIODevice::WriteOnly) ||
            !capture.save(&buffer, "PNG")) {
            pngBytes.clear();
            return false;
        }
        return true;
    };

    bool saveFailed = false;
    if (tasks & CR::PRINT_RAW) {
        if (!ensurePngBytes()) {
            AbstractLogger::error()
              << QObject::tr("Unable to encode raw PNG capture.");
            saveFailed = true;
        } else {
#if defined(Q_OS_WIN)
            std::fflush(stdout);
            _setmode(_fileno(stdout), _O_BINARY);
#endif
            QFile file;
            if (!file.open(stdout, QIODevice::WriteOnly) ||
                file.write(pngBytes) != pngBytes.size()) {
                AbstractLogger::error()
                  << QObject::tr("Unable to write raw PNG capture to stdout.");
                saveFailed = true;
            }
            file.close();
        }
    }

    if (tasks & CR::SAVE) {
        if (req.path().isEmpty()) {
            // A cancelled save dialog means nothing was saved; report it
            // like a failed path save instead of claiming success. The
            // dialog writes the already-encoded bytes when the confirmed
            // extension is PNG (see saveToFilesystemGUIBytes).
            // Audit (D6): hand the saver only bytes that sniff-match the
            // dialog's likely target (PNG), so a pooled JPEG degrades to
            // the saver's own encode instead of a blind reuse; the saver
            // still sniff-gates the final write.
            const QByteArray& bytes =
              (wantBytes && ensurePngBytes()) ? pngBytes : QByteArray();
            saveFailed =
              !saveToFilesystemGUIBytes(capture, bytes, ShowSaveFileDialog);
        } else {
            // Evaluate the save first: `saveFailed || !save...` would
            // short-circuit and skip the requested file save when an
            // earlier task (e.g. raw) already failed. The bytes variant
            // reuses the pooled encode only when it sniff-matches the
            // target extension (audit D6/D7; the saver re-checks). A JPEG
            // target with pooled JPEG bytes must NOT trigger the PNG
            // ensure -- that would discard the pool encode and pay a
            // synchronous double encode (audit D7). Only PNG needs
            // (raw, dialog, .png target) invoke ensurePngBytes().
            const bool targetWantsPng =
              path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive);
            const bool targetWantsJpeg =
              path.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive) ||
              path.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive);
            QByteArray bytes;
            if (targetWantsJpeg && pooledIsJpeg) {
                bytes = pooledBytes;
            } else if (wantBytes && ensurePngBytes() &&
                       ((targetWantsPng && pooledIsPng) || !targetWantsJpeg)) {
                bytes = pngBytes;
            }
            saveFailed =
              !saveToFilesystemBytes(capture, bytes, path) || saveFailed;
        }
    }

    if (tasks & CR::COPY) {
        // Through the daemon-aware copy: a local instance keeps the
        // save-after-copy tail (which reuses the bytes encode above when
        // one exists), while the IPC path serializes the pixmap as before.
        // Audit (D9): prefer the immutable pooled snapshot -- the mutable
        // pngBytes may have been rewritten by a PNG ensure above, losing
        // the pooled JPEG a JPEG clipboard would have reused (consumers
        // sniff-match anyway, so correctness never depended on this).
        const QByteArray& bytes =
          !pooledBytes.isEmpty()
            ? pooledBytes
            : ((!pngBytes.isEmpty()) ? pngBytes : QByteArray());
        if (!FlameshotDaemon::copyToClipboard(capture, bytes)) {
            AbstractLogger::error()
              << QObject::tr("Unable to copy capture to clipboard.");
            saveFailed = true;
        }
    }

    if (tasks & CR::PIN) {
        // The screen path stores the actual cropped selection when a pin is
        // requested. Fall back to `selection` for modes that do not set one.
        QRect pinGeometry = req.pinWindowGeometry();
        if (pinGeometry.isNull()) {
            pinGeometry = selection;
        }
        FlameshotDaemon::createPin(capture, pinGeometry);
        if (mode == CR::SCREEN_MODE || mode == CR::FULLSCREEN_MODE) {
            AbstractLogger::info()
              << QObject::tr("Full screen screenshot pinned to screen");
        }
    }

    if (saveFailed) {
        emit captureFailed();
        return;
    }

#ifdef ENABLE_IMGUR
    if (tasks & CR::UPLOAD) {
        if (!ConfigHandler().uploadWithoutConfirmation()) {
            auto* dialog = new ImgUploadDialog();
            const bool rejected = dialog->exec() == QDialog::Rejected;
            // Not WA_DeleteOnClose: done() only hides, so close-event
            // cleanup never ran on the button path and leaked the dialog.
            delete dialog;
            if (rejected) {
                // Audit: a one-shot CLI only exits on captureTaken/
                // captureFailed (requestCaptureAndWait in main.cpp), so a
                // bare return here parked the process in exec() forever.
                emit captureFailed();
                return;
            }
        }

        ImgUploaderBase* widget = ImgUploaderManager().uploader(capture);
        if (widget == nullptr) {
            emit captureFailed();
            return;
        }
        widget->show();
        widget->activateWindow();
        // NOTE: lambda can't capture 'this' because it might be destroyed later
        CR::ExportTask uploadTasks = static_cast<CR::ExportTask>(tasks);
        QObject::connect(
          widget, &ImgUploaderBase::uploadOk, [=, this](const QUrl& url) {
              if (ConfigHandler().copyURLAfterUpload() &&
                  !(uploadTasks & CR::COPY)) {
                  FlameshotDaemon::copyToClipboard(
                    url.toString(), tr("URL copied to clipboard."));
              }
              widget->showPostUploadDialog();
          });
    }
#endif

    if (!(tasks & CR::UPLOAD)) {
        emit captureTaken(capture);
    }
}

void Flameshot::setExternalWidget(bool b)
{
    // Audit: count-based (see flameshot.h). setExternalWidget(true) per
    // raised widget, (false) per destroyed one; clamped at zero so a
    // stray unbalanced clear cannot underflow the count.
    if (b) {
        ++m_externalWidgetCount;
    } else if (m_externalWidgetCount > 0) {
        --m_externalWidgetCount;
    }
}
bool Flameshot::haveExternalWidget()
{
    return m_externalWidgetCount > 0;
}

// Test seam: exact external-widget count (see m_externalWidgetCount).
int Flameshot::externalWidgetCountForTest() const
{
    return m_externalWidgetCount;
}

// STATIC ATTRIBUTES
Flameshot::Origin Flameshot::m_origin = Flameshot::DAEMON;
