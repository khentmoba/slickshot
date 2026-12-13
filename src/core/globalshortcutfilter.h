// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>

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
#endif
};
