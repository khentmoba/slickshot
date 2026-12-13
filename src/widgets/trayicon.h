#pragma once

#include <QSystemTrayIcon>

class QRect;

class QAction;

class TrayIcon : public QSystemTrayIcon
{
    Q_OBJECT
public:
    TrayIcon(QObject* parent = nullptr);
    virtual ~TrayIcon();

#if !defined(DISABLE_UPDATE_CHECKER)
    QAction* appUpdates();
#endif

private:
    void initTrayIcon();
    void initMenu();
    void initScreenMenu();
    void updateCaptureActionShortcut();
#if !defined(DISABLE_UPDATE_CHECKER)
    void updateCheckUpdatesMenuVisibility();
#endif

    void startGuiCapture();
    void startGuiCaptureOnScreen(int screenIndex);
    void startGuiCaptureOnScreen(class QScreen* screen);
    // Re-resolves a screen index captured at menu-trigger time against the
    // live screen list; falls back to the cursor screen when stale (a
    // monitor was unplugged/reordered in the deferral window).
    int validatedScreenIndex(int screenIndex) const;
    int validatedScreenIndex(class QScreen* screen) const;

    QMenu* m_menu{ nullptr };
    QMenu* m_screenMenu{ nullptr };
    // Last screen list the submenu was built from; lets aboutToShow skip
    // the rebuild when nothing changed (hotplug churn protection).
    QStringList m_lastScreenMenuKeys;
    QAction* m_captureAction;
    QAction* m_launcherAction;
    QAction* m_infoAction;
#if !defined(DISABLE_UPDATE_CHECKER)
    QAction* m_appUpdates;
#endif
};
