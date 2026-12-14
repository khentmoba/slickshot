// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "globalshortcutfilter.h"
#include "core/flameshot.h"
#include "utils/confighandler.h"
#include "utils/shortcututils.h"
#if defined(Q_OS_WIN)
#include "utils/windowshdrcapture.h"
#endif

#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QList>
#include <QScreen>
#include <QThreadPool>
#include <QTimer>
#include <atomic>

#if defined(Q_OS_WIN)
namespace {
// Audit R1: Windows silently removes a WH_KEYBOARD_LL hook that exceeds
// its timeout. The filter only warns at install-failure time and only
// force-reinstalls at startup+5s and on display/power events, so a
// mid-session removal left Win+Shift+S/PrintScreen interception dead
// until a display change. A 60 s watchdog re-syncs when the hook is
// needed; the RegisterHotKey fallbacks cover the gaps for plain
// PrintScreen/Win+Shift+S.
constexpr int kHookWatchdogIntervalMs = 60 * 1000;
} // namespace
#endif

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>

HHOOK GlobalShortcutFilter::s_keyboardHook = nullptr;
GlobalShortcutFilter* GlobalShortcutFilter::s_filterInstance = nullptr;
bool GlobalShortcutFilter::s_winShiftSConsumed = false;
bool GlobalShortcutFilter::s_prntScrConsumed = false;
bool GlobalShortcutFilter::s_replaceSnippingTool = false;
bool GlobalShortcutFilter::s_intlBackslashCapture = false;
bool GlobalShortcutFilter::s_hotkeyRegistered[3] = { false, false, false };
bool GlobalShortcutFilter::s_hotkeyWarned[3] = { false, false, false };
// Audit D9: coalescing flag for the display-change HDR warm-up (GUI
// thread sets it; the pool worker clears it).
std::atomic<bool> GlobalShortcutFilter::s_hdrWarmInFlight{ false };

#ifndef MOD_NOREPEAT
#define MOD_NOREPEAT 0x4000
#endif

LRESULT CALLBACK GlobalShortcutFilter::lowLevelKeyboardProc(int nCode,
                                                            WPARAM wParam,
                                                            LPARAM lParam)
{
    if (nCode == HC_ACTION && s_filterInstance) {
        KBDLLHOOKSTRUCT* pKey = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);

        if ((pKey->flags & LLKHF_INJECTED) != 0) {
            return CallNextHookEx(s_keyboardHook, nCode, wParam, lParam);
        }

        // A matching WM_KEYUP can be missed (e.g. when triggering a capture
        // changes focus). Expire stale "consumed" flags after a bounded time
        // so the next press is still able to trigger a capture.
        static QElapsedTimer winShiftConsumedAt;
        static QElapsedTimer prntScrConsumedAt;
        static QElapsedTimer intlBackslashConsumedAt;
        static bool intlBackslashConsumed = false;
        constexpr qint64 consumedTimeoutMs = 5000;
        if (intlBackslashConsumed &&
            intlBackslashConsumedAt.hasExpired(consumedTimeoutMs)) {
            intlBackslashConsumed = false;
        }
        if (s_winShiftSConsumed &&
            winShiftConsumedAt.hasExpired(consumedTimeoutMs)) {
            s_winShiftSConsumed = false;
        }
        if (s_prntScrConsumed &&
            prntScrConsumedAt.hasExpired(consumedTimeoutMs)) {
            s_prntScrConsumed = false;
        }

        // Releasing one of the combo modifiers ends the gesture too.
        if ((wParam == WM_KEYUP || wParam == WM_SYSKEYUP) &&
            (pKey->vkCode == VK_SHIFT || pKey->vkCode == VK_LSHIFT ||
             pKey->vkCode == VK_RSHIFT || pKey->vkCode == VK_LWIN ||
             pKey->vkCode == VK_RWIN || pKey->vkCode == VK_CONTROL ||
             pKey->vkCode == VK_LCONTROL || pKey->vkCode == VK_RCONTROL ||
             pKey->vkCode == VK_MENU || pKey->vkCode == VK_LMENU ||
             pKey->vkCode == VK_RMENU)) {
            s_winShiftSConsumed = false;
            s_prntScrConsumed = false;
            intlBackslashConsumed = false;
        }

        // If a keyup was missed (focus changed between down and up), the key
        // is physically up at the next event. Clearing the consumed flag
        // only on OTHER keys' events gives saw-up memory: the key's own
        // keyup must keep its swallow below, and its own next keydown's
        // async state already reads down, so the saw-up from an intervening
        // other-key event is what marks that press fresh. A press after a
        // fully missed event stream falls back to the 5 s expiry above.
        // saw-up is cleared once the fresh press consumes it, so held-key
        // auto-repeat (no intervening observed up) still suppresses.
        static bool winShiftSSawUp = false;
        static bool prntScrSawUp = false;
        static bool intlBackslashSawUp = false;
        const bool sDownNow = (GetAsyncKeyState('S') & 0x8000) != 0;
        const bool prntDownNow = (GetAsyncKeyState(VK_SNAPSHOT) & 0x8000) != 0;
        const bool intlDownNow = (GetAsyncKeyState(VK_OEM_102) & 0x8000) != 0;
        // vkCode is always uppercase; 's' would be VK_F4.
        const bool isSKey = (pKey->vkCode == 'S');
        if (!isSKey && !sDownNow) {
            winShiftSSawUp = true;
        }
        if (pKey->vkCode != VK_SNAPSHOT && !prntDownNow) {
            prntScrSawUp = true;
        }
        if (pKey->vkCode != VK_OEM_102 && !intlDownNow) {
            intlBackslashSawUp = true;
        }
        if ((wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) && isSKey &&
            winShiftSSawUp && sDownNow) {
            winShiftSSawUp = false;
            s_winShiftSConsumed = false;
        }
        if ((wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) &&
            pKey->vkCode == VK_SNAPSHOT && prntScrSawUp && prntDownNow) {
            prntScrSawUp = false;
            s_prntScrConsumed = false;
        }
        if ((wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) &&
            pKey->vkCode == VK_OEM_102 && intlBackslashSawUp && intlDownNow) {
            intlBackslashSawUp = false;
            intlBackslashConsumed = false;
        }

        // ISO layouts report the key between Left Shift and Z as VK_OEM_102
        // (scan code 0x56), while Qt maps it to Key_Backslash and QHotkey
        // registers VK_OEM_5. When Ctrl+\  is the capture shortcut, honour the
        // physical key as well so the configured hotkey actually works.
        if (s_intlBackslashCapture && pKey->vkCode == VK_OEM_102) {
            if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                const bool ctrlDown =
                  (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                const bool shiftDown =
                  (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                const bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                const bool winDown =
                  ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                  ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);
                if (ctrlDown && !shiftDown && !altDown && !winDown) {
                    const bool isRepeat =
                      intlBackslashConsumed &&
                      ((GetAsyncKeyState(VK_OEM_102) & 0x8000) != 0);
                    intlBackslashConsumed = true;
                    intlBackslashConsumedAt.start();
                    if (!isRepeat) {
                        QMetaObject::invokeMethod(
                          qApp,
                          []() {
                              Flameshot::instance()->requestCapture(
                                CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
                          },
                          Qt::QueuedConnection);
                    }
                    return 1;
                }
            } else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                if (intlBackslashConsumed) {
                    intlBackslashConsumed = false;
                    return 1;
                }
            }
        }

        if (s_replaceSnippingTool &&
            (pKey->vkCode == 'S' || pKey->vkCode == VK_SNAPSHOT)) {
            bool winDown = (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 ||
                           (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
            bool shiftDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;

            // Intercept Win + Shift + S (Windows Snipping Tool default
            // shortcut)
            if (pKey->vkCode == 'S') {
                if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                    if (winDown && shiftDown && !ctrlDown && !altDown) {
                        const bool isRepeat =
                          s_winShiftSConsumed &&
                          ((GetAsyncKeyState('S') & 0x8000) != 0);
                        s_winShiftSConsumed = true;
                        winShiftConsumedAt.start();
                        if (!isRepeat) {
                            // No SendInput here: a blocking syscall inside
                            // WH_KEYBOARD_LL can get the hook silently
                            // removed (timeout), and injected 0xFF keys leak
                            // into the focused app. Consuming the 'S'
                            // keydown and keyup (return 1) below already
                            // suppresses Start Menu / Snipping Tool.
                            // Asynchronously trigger capture so hook returns
                            // immediately (< 1ms)
                            QMetaObject::invokeMethod(
                              qApp,
                              []() {
                                  Flameshot::instance()->requestCapture(
                                    CaptureRequest(
                                      CaptureRequest::GRAPHICAL_MODE));
                              },
                              Qt::QueuedConnection);
                        }

                        return 1; // Consume key! Windows Snipping Tool never
                                  // receives it
                    }
                } else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                    if (s_winShiftSConsumed) {
                        s_winShiftSConsumed = false;
                        return 1;
                    }
                }
            }

            // Intercept PrintScreen (VK_SNAPSHOT)
            if (pKey->vkCode == VK_SNAPSHOT) {
                if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                    if (!winDown && !ctrlDown && !altDown) {
                        const bool isRepeat =
                          s_prntScrConsumed &&
                          ((GetAsyncKeyState(VK_SNAPSHOT) & 0x8000) != 0);
                        s_prntScrConsumed = true;
                        prntScrConsumedAt.start();
                        if (!isRepeat) {
                            if (shiftDown) {
#ifdef ENABLE_IMGUR
                                QMetaObject::invokeMethod(
                                  qApp,
                                  []() { Flameshot::instance()->history(); },
                                  Qt::QueuedConnection);
#else
                                QMetaObject::invokeMethod(
                                  qApp,
                                  []() {
                                      Flameshot::instance()->requestCapture(
                                        CaptureRequest(
                                          CaptureRequest::GRAPHICAL_MODE));
                                  },
                                  Qt::QueuedConnection);
#endif
                            } else {
                                QMetaObject::invokeMethod(
                                  qApp,
                                  []() {
                                      Flameshot::instance()->requestCapture(
                                        CaptureRequest(
                                          CaptureRequest::GRAPHICAL_MODE));
                                  },
                                  Qt::QueuedConnection);
                            }
                        }
                        return 1; // Consume key!
                    }
                } else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                    if (s_prntScrConsumed) {
                        s_prntScrConsumed = false;
                        return 1;
                    }
                }
            }
        }
    }
    return CallNextHookEx(s_keyboardHook, nCode, wParam, lParam);
}

// Audit: register one fallback hotkey, warning at most once per failure
// episode (reset on success) so a permanently-conflicting app does not
// spam the log every watchdog tick. A member function (not a free helper)
// because the registration state is private.
bool GlobalShortcutFilter::registerOneHotkey(int id,
                                             UINT modifiers,
                                             UINT vk,
                                             const char* label)
{
    const bool ok = RegisterHotKey(NULL, id, modifiers | MOD_NOREPEAT, vk) ||
                    RegisterHotKey(NULL, id, modifiers, vk);
    // Capture the error before the stream insertions below (which may call
    // Win32 themselves and overwrite the thread's last-error).
    const DWORD err = ok ? ERROR_SUCCESS : GetLastError();
    if (!ok && !s_hotkeyWarned[id - 1]) {
        s_hotkeyWarned[id - 1] = true;
        qWarning() << "Flameshot:" << label
                   << "hotkey could not be registered (error " << err << ")";
    }
    if (ok) {
        s_hotkeyWarned[id - 1] = false;
    }
    s_hotkeyRegistered[id - 1] = ok;
    return ok;
}

bool GlobalShortcutFilter::hotkeysNeedRetry() const
{
    if (!s_replaceSnippingTool) {
        return false;
    }
    return !s_hotkeyRegistered[0] || !s_hotkeyRegistered[1] ||
           !s_hotkeyRegistered[2];
}

void GlobalShortcutFilter::reinstallHookOnly()
{
    const bool needHook = s_replaceSnippingTool || s_intlBackslashCapture;
    if (s_keyboardHook != nullptr) {
        // Force-reinstall when needed; clear when interception is off.
        UnhookWindowsHookEx(s_keyboardHook);
        s_keyboardHook = nullptr;
    }
    if (needHook && s_keyboardHook == nullptr) {
        s_keyboardHook = SetWindowsHookEx(
          WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandle(NULL), 0);
        if (s_keyboardHook != nullptr && m_hookRetryTimer != nullptr) {
            // Audit (review D2): a successful install cancels any armed
            // retry; failure re-arms below.
            m_hookRetryTimer->stop();
            m_hookInstallWarned = false;
        }
        if (s_keyboardHook == nullptr) {
            const DWORD err = GetLastError();
            if (!m_hookInstallWarned) {
                m_hookInstallWarned = true;
                qWarning() << "Flameshot: low-level keyboard hook could not be "
                              "installed (error "
                           << err << ")";
            }
            s_winShiftSConsumed = false;
            s_prntScrConsumed = false;
            // Audit: retry in ~1 s instead of waiting out the 60 s
            // watchdog tick. The RegisterHotKey fallbacks cover
            // PrintScreen/Win+Shift+S meanwhile, but the hook-only
            // Ctrl+\ (IntlBackslash) capture would otherwise stay dead
            // for up to a minute. A persistent failure keeps retrying
            // at this short interval until it succeeds or the config
            // turns interception off (syncHotkeys clears the timer).
            if (m_hookRetryTimer != nullptr) {
                m_hookRetryTimer->stop();
                m_hookRetryTimer->start();
            }
        }
    }
}

void GlobalShortcutFilter::warmUpHdrMonitorsAfterDisplayChange()
{
#if defined(Q_OS_WIN)
    // Audit D9: coalesce bursts and run on QThreadPool (joined by the
    // pool at exit) instead of a detached std::thread -- the detached
    // version was unbounded on bursts, could throw std::system_error on
    // the GUI thread, and raced windowshdrcapture statics at exit.
    // Snapshot POD HMONITOR handles on the GUI thread and warm by handle
    // on the worker (mirrors FlameshotDaemon's startup warm-up):
    // QPointer<QScreen> is not thread-safe, so handing guards to the
    // worker raced screen destruction during unplug. The warm-up itself
    // try_locks and skips busy monitors.
    if (s_hdrWarmInFlight) {
        return;
    }
    QList<HMONITOR> monitors;
    for (QScreen* screen : QGuiApplication::screens()) {
        if (HMONITOR handle = WindowsHdrCapture::monitorHandleFor(screen)) {
            monitors.append(handle);
        }
    }
    if (monitors.isEmpty()) {
        return;
    }
    s_hdrWarmInFlight.store(true, std::memory_order_release);
    QThreadPool::globalInstance()->start([monitors]() {
        for (HMONITOR monitor : monitors) {
            if (monitor) {
                WindowsHdrCapture::warmUpMonitor(monitor);
            }
        }
        s_hdrWarmInFlight.store(false, std::memory_order_release);
    });
#endif
}

void GlobalShortcutFilter::syncHotkeys(bool forceReinstall)
{
    const bool needHook = s_replaceSnippingTool || s_intlBackslashCapture;
    if (forceReinstall) {
        // Audit: the watchdog path reinstalls only the hook; the
        // RegisterHotKey trio below is re-registered only for IDs that
        // previously failed (or on config change, which funnels here).
        reinstallHookOnly();
    } else {
        if (!needHook && s_keyboardHook != nullptr) {
            UnhookWindowsHookEx(s_keyboardHook);
            s_keyboardHook = nullptr;
            // Audit (review D2): interception off -> no retry pending.
            if (m_hookRetryTimer != nullptr) {
                m_hookRetryTimer->stop();
            }
        }
        if (needHook && s_keyboardHook == nullptr) {
            s_keyboardHook = SetWindowsHookEx(
              WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandle(NULL), 0);
            if (s_keyboardHook != nullptr && m_hookRetryTimer != nullptr) {
                m_hookRetryTimer->stop();
                m_hookInstallWarned = false;
            }
            if (s_keyboardHook == nullptr) {
                const DWORD err = GetLastError();
                if (!m_hookInstallWarned) {
                    m_hookInstallWarned = true;
                    qWarning()
                      << "Flameshot: low-level keyboard hook could not "
                         "be installed (error "
                      << err << ")";
                }
                s_winShiftSConsumed = false;
                s_prntScrConsumed = false;
                // Same short retry as reinstallHookOnly() (see there).
                if (m_hookRetryTimer != nullptr) {
                    m_hookRetryTimer->stop();
                    m_hookRetryTimer->start();
                }
            }
        }
    }

    if (s_replaceSnippingTool) {
        // Fallback hotkeys in case the hook is temporarily bypassed.
        // Audit: (re)register only IDs that are not currently registered,
        // so a healthy sync does not churn all three chords. forceReinstall
        // (watchdog/display/power) retries only failed registrations.
        if (!s_hotkeyRegistered[0]) {
            registerOneHotkey(1, 0, VK_SNAPSHOT, "PrintScreen");
        }
        if (!s_hotkeyRegistered[1]) {
            registerOneHotkey(2, MOD_SHIFT, VK_SNAPSHOT, "Shift+PrintScreen");
        }
        if (!s_hotkeyRegistered[2]) {
            registerOneHotkey(3, MOD_WIN | MOD_SHIFT, 'S', "Win+Shift+S");
        }
    } else {
        UnregisterHotKey(NULL, 1);
        UnregisterHotKey(NULL, 2);
        UnregisterHotKey(NULL, 3);
        s_hotkeyRegistered[0] = s_hotkeyRegistered[1] = s_hotkeyRegistered[2] =
          false;
        s_hotkeyWarned[0] = s_hotkeyWarned[1] = s_hotkeyWarned[2] = false;
    }
}
#endif

GlobalShortcutFilter::GlobalShortcutFilter(QObject* parent)
  : QObject(parent)
{
#if defined(Q_OS_WIN)
    s_filterInstance = this;
    s_replaceSnippingTool = ConfigHandler().replaceSnippingTool();
    s_intlBackslashCapture =
      shortcututils::needsIntlBackslashFallback(QKeySequence(
        ConfigHandler().shortcut(QStringLiteral("TAKE_SCREENSHOT"))));

    // Audit (review D2): create the retry timer BEFORE the initial
    // syncHotkeys() call, so a startup hook failure can arm the 1 s
    // retry (previously the timer did not exist yet and the failure
    // waited out the 60 s watchdog).
    m_hookRetryTimer = new QTimer(this);
    m_hookRetryTimer->setSingleShot(true);
    m_hookRetryTimer->setInterval(1000);
    connect(m_hookRetryTimer, &QTimer::timeout, this, [this]() {
        if ((s_replaceSnippingTool || s_intlBackslashCapture) &&
            s_keyboardHook == nullptr) {
            reinstallHookOnly();
        }
    });

    syncHotkeys();

    // Re-sync once after startup settles in case boot-time shell initialization
    // caused initial hook or hotkey registration to fail or be evicted.
    QTimer::singleShot(5000, this, [this]() {
        if (!s_winShiftSConsumed && !s_prntScrConsumed) {
            syncHotkeys(true);
        }
    });

    // Audit R1: periodic watchdog. Windows silently removes a timed-out
    // WH_KEYBOARD_LL hook; without this the interception stayed dead
    // until a display change. Audit: reinstall only the hook (no
    // RegisterHotKey churn); failed hotkey registrations are retried
    // separately, at most once per failure episode.
    // Audit (L3/D2): the watchdog must reinstall periodically. Windows
    // removes a timed-out WH_KEYBOARD_LL hook silently WITHOUT clearing
    // our handle, and there is no liveness query for a low-level hook --
    // a nullptr-only check would never observe the loss, leaving the
    // Intl-backslash Ctrl+\ chord (which has no RegisterHotKey fallback)
    // dead until a display/power/config event. The brief unhook/reinstall
    // gap is accepted: the RegisterHotKey fallbacks cover PrintScreen /
    // Win+Shift+S through it, and only the rare Ctrl+\ press inside the
    // gap window can slip through.
    m_hookWatchdog = new QTimer(this);
    m_hookWatchdog->setInterval(kHookWatchdogIntervalMs);
    connect(m_hookWatchdog, &QTimer::timeout, this, [this]() {
        if (s_replaceSnippingTool || s_intlBackslashCapture) {
            reinstallHookOnly();
        }
        if (hotkeysNeedRetry()) {
            syncHotkeys(true);
        }
    });
    m_hookWatchdog->start();

    connect(ConfigHandler::getInstance(),
            &ConfigHandler::fileChanged,
            this,
            [this]() {
                const bool newVal = ConfigHandler().replaceSnippingTool();
                const bool newIntl = shortcututils::needsIntlBackslashFallback(
                  QKeySequence(ConfigHandler().shortcut(
                    QStringLiteral("TAKE_SCREENSHOT"))));
                if (newVal != s_replaceSnippingTool ||
                    newIntl != s_intlBackslashCapture) {
                    s_replaceSnippingTool = newVal;
                    s_intlBackslashCapture = newIntl;
                    s_winShiftSConsumed = false;
                    s_prntScrConsumed = false;
                    syncHotkeys();
                }
            });
#endif
}

GlobalShortcutFilter::~GlobalShortcutFilter()
{
#if defined(Q_OS_WIN)
    if (s_keyboardHook) {
        UnhookWindowsHookEx(s_keyboardHook);
        s_keyboardHook = nullptr;
    }
    s_filterInstance = nullptr;

    UnregisterHotKey(NULL, 1);
    UnregisterHotKey(NULL, 2);
    UnregisterHotKey(NULL, 3);
    // Audit D1: keep the cached registration state truthful across
    // teardown/recreation cycles (mirrors the syncHotkeys() else-branch),
    // or a recreated filter would skip re-registering dead chords forever.
    s_hotkeyRegistered[0] = s_hotkeyRegistered[1] = s_hotkeyRegistered[2] =
      false;
    s_hotkeyWarned[0] = s_hotkeyWarned[1] = s_hotkeyWarned[2] = false;
#endif
}

bool GlobalShortcutFilter::nativeEventFilter(const QByteArray& eventType,
                                             void* message,
                                             qintptr* result)
{
    Q_UNUSED(eventType)
    Q_UNUSED(result)

#if defined(Q_OS_WIN)
    if (eventType != QByteArrayLiteral("windows_generic_MSG") &&
        eventType != QByteArrayLiteral("windows_dispatcher_MSG")) {
        return false;
    }
    MSG* msg = static_cast<MSG*>(message);
    if (msg->message == WM_KILLFOCUS) {
        // Focus loss means a matching keyup may never arrive.
        s_winShiftSConsumed = false;
        s_prntScrConsumed = false;
    }
    if ((msg->message == WM_POWERBROADCAST &&
         (msg->wParam == PBT_APMRESUMEAUTOMATIC ||
          msg->wParam == PBT_APMRESUMESUSPEND ||
          msg->wParam == PBT_APMRESUMECRITICAL)) ||
        msg->message == WM_DISPLAYCHANGE) {
        s_winShiftSConsumed = false;
        s_prntScrConsumed = false;
        if (msg->message == WM_DISPLAYCHANGE) {
            // HDR verdicts and monitor handles may have changed; re-probe
            // on the next capture instead of trusting the cache.
            WindowsHdrCapture::invalidateHdrCache();
            // Audit: re-warm the duplication for currently attached
            // monitors so the first capture after a replug / HDR toggle
            // does not pay the first-touch frame wait on the hotkey path.
            QMetaObject::invokeMethod(
              this,
              [this]() { warmUpHdrMonitorsAfterDisplayChange(); },
              Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
          this,
          [this]() {
              if (!s_winShiftSConsumed && !s_prntScrConsumed) {
                  syncHotkeys(true);
              }
          },
          Qt::QueuedConnection);
    }
    if (msg->message == WM_HOTKEY) {
        const quint32 keycode = HIWORD(msg->lParam);
        const quint32 modifiers = LOWORD(msg->lParam);

        if (s_replaceSnippingTool) {
            if (('S' == keycode || 's' == keycode) &&
                ((modifiers & MOD_WIN) && (modifiers & MOD_SHIFT))) {
                Flameshot::instance()->requestCapture(
                  CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
                return true;
            }

#ifdef ENABLE_IMGUR
            // Show screenshots history
            if (VK_SNAPSHOT == keycode && MOD_SHIFT == modifiers) {
                Flameshot::instance()->history();
                return true;
            }
#else
            // Audit R1: Without Imgur the Shift+PrintScreen fallback hotkey
            // (ID 2) is registered unconditionally; treat it exactly like
            // plain PrintScreen instead of eating the key with no action
            // when the low-level hook is bypassed. (The hook itself treats
            // Shift+PrintScreen as a plain capture when Imgur is compiled
            // out; the WM_HOTKEY path used to do nothing, so a
            // silently-removed hook degraded Shift+PrintScreen
            // inconsistently.)
            if (VK_SNAPSHOT == keycode && MOD_SHIFT == modifiers) {
                Flameshot::instance()->requestCapture(
                  CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
                return true;
            }
#endif
            // Capture screen
            if (VK_SNAPSHOT == keycode && 0 == modifiers) {
                Flameshot::instance()->requestCapture(
                  CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
                return true;
            }
        }
    }
#endif
    return false; // Forward event to Qt
}
