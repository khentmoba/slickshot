// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>

#include <atomic>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>
#endif

class GlobalShortcutFilter
  : public QObject
  , public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    explicit GlobalShortcutFilter(QObject* parent = nullptr);
    ~GlobalShortcutFilter() override;

    bool nativeEventFilter(const QByteArray& eventType,
                           void* message,
                           qintptr* result) override;

private:
#if defined(Q_OS_WIN)
    void syncHotkeys(bool forceReinstall = false);
    // Audit D9: re-warm HDR duplication for currently attached monitors
    // after a display change invalidated the caches, so the first capture
    // after a replug / HDR toggle does not pay the up-to-1 s first-touch
    // frame wait on the hotkey path. Coalesced (one in-flight warm-up;
    // bursts reuse it) and run on QThreadPool -- never a detached
    // std::thread (unbounded, can throw, races statics at exit).
    void warmUpHdrMonitorsAfterDisplayChange();
    static std::atomic<bool> s_hdrWarmInFlight;
    bool registerOneHotkey(int id, UINT modifiers, UINT vk, const char* label);
    // Audit: reinstall only the LL hook (watchdog path). The RegisterHotKey
    // trio is only (re)registered when a previous registration failed or
    // the config changed, instead of every 60 s.
    void reinstallHookOnly();
    // Audit: true while any of the three fallback hotkeys is unregistered
    // and still wanted, so the watchdog retries only failed registrations.
    bool hotkeysNeedRetry() const;
    static LRESULT CALLBACK lowLevelKeyboardProc(int nCode,
                                                 WPARAM wParam,
                                                 LPARAM lParam);
    static HHOOK s_keyboardHook;
    static GlobalShortcutFilter* s_filterInstance;
    static bool s_winShiftSConsumed;
    static bool s_prntScrConsumed;
    static bool s_replaceSnippingTool;
    static bool s_intlBackslashCapture;
    // Audit: per-hotkey registration state (IDs 1-3). A failed registration
    // (another app owns the chord) is remembered so the watchdog retries
    // only what failed instead of churning all three every minute.
    static bool s_hotkeyRegistered[3];
    static bool s_hotkeyWarned[3];
    // Audit R1: QTimer member so the watchdog lives as long as the filter.
    QTimer* m_hookWatchdog = nullptr;
    // Audit: one-shot ~1 s retry after a failed hook install, instead of
    // waiting out the 60 s watchdog tick (the hook-only Ctrl+\ capture
    // stayed dead for up to a minute).
    QTimer* m_hookRetryTimer = nullptr;
    // Audit (review D10): warn once per hook-install failure episode
    // (reset on success), so a persistent failure retried every ~1 s
    // does not spam the log at 60x the old watchdog cadence.
    bool m_hookInstallWarned = false;
#endif
};
