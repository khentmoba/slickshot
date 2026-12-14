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
    // Test seam: exact external-widget count (see m_externalWidgetCount).
    int externalWidgetCountForTest() const;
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
    // Async export: when a task needs already-encoded bytes (PRINT_RAW,
    // PNG/JPEG-path SAVE, save-after-copy, JPEG clipboard), the encode runs
    // on the thread pool and the remaining dispatch (geometry print, file
    // save, clipboard, pin, upload, captureTaken/captureFailed) lands back
    // on the GUI thread. The capture pixmap is held by value in the pool
    // task, never a raw pointer into a widget that may be destroyed.
    void exportCaptureWithPng(const QPixmap& capture,
                              const QByteArray& pngBytes,
                              const QRect& selection,
                              const CaptureRequest& req);
    // Same, but @p owner (the capture widget) stays alive -- hidden, not
    // deleted -- until the pool encode finishes, then is closed from the
    // completion callback (review D3). A null owner means the caller
    // keeps the capture in progress itself (screen/full/instant guards).
    void exportCaptureWithPng(const QPixmap& capture,
                              const QByteArray& pngBytes,
                              const QRect& selection,
                              const CaptureRequest& req,
                              QWidget* owner);
    // Synchronous dispatch core of exportCaptureWithPng(): runs on the
    // GUI thread with any needed encoded bytes already produced (or encodes
    // lazily as before when preencodedPng is empty). When the encode is
    // still pending and @p owner is non-null, the owner is kept alive
    // (detached from WA_DeleteOnClose destruction) until completion and
    // closed from the callback; a null owner defers to the callers'
    // capture-in-progress guard.
    void exportCapture(const QPixmap& capture,
                       const QRect& selection,
                       const CaptureRequest& req,
                       const QByteArray& preencodedPng);
    // Format-aware dispatch core (kept for source compatibility with
    // the audit branch; the format is sniffed from the bytes, so an
    // empty or PNG @p encodedFormat is assumed -- see flameshot.cpp).
    void exportCapture(const QPixmap& capture,
                       const QRect& selection,
                       const CaptureRequest& req,
                       const QByteArray& preencodedPng,
                       const QByteArray& encodedFormat);
    // Same 3-arg dispatch (exportCaptureWithPng with empty bytes), but
    // @p guardReleased is the caller's CaptureGuard flag: when the PNG
    // encode defers to the pool (null owner), the flag is set so the
    // guard stays claimed until the completion callback releases it
    // (audit B2: the stack guard alone used to clear m_captureInProgress
    // as soon as the encode was scheduled).
    void exportCapture(const QPixmap& capture,
                       const QRect& selection,
                       const CaptureRequest& req,
                       bool* guardReleased);
    void exportCaptureWithPngImpl(const QPixmap& capture,
                                  const QByteArray& pngBytes,
                                  const QRect& selection,
                                  const CaptureRequest& req,
                                  QWidget* owner,
                                  bool* deferredToCaller = nullptr);

public:
    // Marks @p widget as finishing its async export (hidden, must not be
    // re-shown or closed by duplicate activations). Called by
    // CaptureWidget at the start of its deferred close.
    void markPendingExport(QWidget* widget);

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
    // Audit: a COUNT, not a boolean. Two external widgets could be alive
    // at once; the old boolean was cleared by the first widget's
    // destroyed(), letting a one-shot CLI exit (requestCaptureAndWait)
    // underneath the second.
    int m_externalWidgetCount = 0;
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
    // Owner kept alive across a pending export (reviews D3, D10, D11):
    // set by CaptureWidget when its close defers for the effect poll
    // (BEFORE hiding), and by the PNG-encode path while the pool encode
    // runs. Non-null means "a capture is finishing": duplicate gui()
    // calls must never re-show/close that widget, and the flag is
    // cleared only after the completion dispatch, and only by the
    // callback that owns it. (Declared here, NOT under `public slots:`:
    // a data member inside a slots section breaks moc -- review D13.)
    QPointer<QWidget> m_pendingExportOwner;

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
