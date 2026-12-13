// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "core/capturerequest.h"
#include "widgets/capture/capturewidget.h"

#include <QObject>
#include <QPointer>
#include <QVersionNumber>
#include <QWindow>

class ConfigWindow;
class InfoWindow;
class CaptureLauncher;
class QWidget;
#ifdef ENABLE_IMGUR
class UploadHistory;
#endif
#if (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
class QHotkey;
#endif

enum ErrCode : uint8_t
{
    E_OK = 0,
    E_GENERAL,
    E_ABORTED,
    E_DBUSCONN,
    E_SIG_BASE = 128,
    E_SIGINT = E_SIG_BASE + 2,
    E_SIGTERM = E_SIG_BASE + 15,
};

class Flameshot : public QObject
{
    Q_OBJECT

public:
    enum Origin
    {
        CLI,
        DAEMON
    };

    static Flameshot* instance();

public slots:
    CaptureWidget* gui(
      const CaptureRequest& req = CaptureRequest::GRAPHICAL_MODE);
    void screen(CaptureRequest req, int const screenNumber = -1);
    void full(const CaptureRequest& req);
    void instantCapture(const CaptureRequest& req);
    void launcher();
    void config();

    void info();

#ifdef ENABLE_IMGUR
    void history();
#endif

    void openSavePath();

    QVersionNumber getVersion();

public:
    static void setOrigin(Origin origin);
    static Origin origin();
    void setExternalWidget(bool b);
    bool haveExternalWidget();
    // Audit: true while a capture is in progress or a delayed capture is
    // pending (requestCapture() would silent-return). Callers that disable
    // UI pending a captureTaken/captureFailed must check this first.
    bool isCaptureInProgress() const
    {
        return m_captureInProgress || m_delayedCapturePending;
    }

signals:
    void captureTaken(QPixmap p);
    void captureFailed();

public slots:
    void requestCapture(const CaptureRequest& request);
    void exportCapture(const QPixmap& p,
                       const QRect& selection,
                       const CaptureRequest& req);

private:
    Flameshot();
    // Audit D5/D13: tri-state config resolution. A nested call during the
    // outer modal exec() must silent-return (duplicate suppression, like
    // beginCapture()) instead of being reported as a failure -- in
    // one-shot CLI a deferred captureFailed exits the process under the
    // outer capture the user is resolving.
    enum class ConfigResolution
    {
        Resolved,
        Rejected,
        Duplicate
    };
    ConfigResolution resolveAnyConfigErrors();
    bool beginCapture();
    void endCapture();

    // class members
    static Origin m_origin;
    bool m_haveExternalWidget;
    bool m_guiOpening = false;
    // True while any capture (grab, monitor picker nested loop, or the
    // capture window) is in progress. A second hotkey during that window
    // must be ignored, never fail the in-progress capture.
    bool m_captureInProgress = false;
    // True while a --delay request is scheduled (B3): covers the window
    // between dispatch in requestCapture() and the delayed entry point
    // claiming m_captureInProgress, so a second delayed request cannot
    // schedule a twin grab. Cleared when the delayed entry point runs.
    bool m_delayedCapturePending = false;

    QPointer<CaptureWidget> m_captureWindow;
    QPointer<InfoWindow> m_infoWindow;
    QPointer<CaptureLauncher> m_launcherWindow;
    QPointer<ConfigWindow> m_configWindow;

#if defined(Q_OS_MACOS)
public:
    void showDockIcon(QWidget* window);

private:
    void onWindowVisibilityChanged(QWindow::Visibility newVisibility);
    int m_dockIconVisibleCount = 0;
#endif

#if (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    void registerGlobalHotkeys();
    // Audit P3: only tear down/rebuild the QHotkeys when a shortcut
    // sequence actually changed, not on every config file write.
    void registerGlobalHotkeysIfChanged();
    bool m_globalHotkeysInitialized = false;
    QKeySequence m_registeredScreenshotSeq;
    QKeySequence m_registeredInstantSeq;
    QKeySequence m_registeredDirectSeq;
    QHotkey* m_HotkeyScreenshotCapture;
    QHotkey* m_HotkeyScreenshotCaptureInstant;
    QHotkey* m_HotkeyInstantDirect;
#endif
#if (defined(Q_OS_MACOS) && ENABLE_IMGUR)
    void registerHistoryHotkey();
    QKeySequence m_registeredHistorySeq;
    QHotkey* m_HotkeyScreenshotHistory;
#endif
};
