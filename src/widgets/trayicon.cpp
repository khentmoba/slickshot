#include "trayicon.h"
#include "core/capturerequest.h"
#include "core/flameshot.h"
#include "core/flameshotdaemon.h"
#include "core/qguiappcurrentscreen.h"
#include "utils/confighandler.h"
#include "utils/globalvalues.h"
#include "widgets/capture/capturewidget.h"

#include <QApplication>
#include <QGuiApplication>
#include <QMenu>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

#if defined(Q_OS_MACOS)
#include <QOperatingSystemVersion>
#endif

TrayIcon::TrayIcon(QObject* parent)
  : QSystemTrayIcon(parent)
  , m_screenMenu(nullptr)
{
    initMenu();
    initScreenMenu();

    // Refresh the screen submenu when displays change, so a hot-plugged
    // or removed monitor is reflected without waiting for the next open.
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen*) {
        initScreenMenu();
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen*) {
        initScreenMenu();
    });

    setToolTip(QStringLiteral("SlickShot"));
#if defined(Q_OS_MACOS)
    // Because of the following issues on MacOS "Catalina":
    // https://bugreports.qt.io/browse/QTBUG-86393
    // https://developer.apple.com/forums/thread/126072
    auto currentMacOsVersion = QOperatingSystemVersion::current();
    if (currentMacOsVersion >= QOperatingSystemVersion::MacOSBigSur) {
        setContextMenu(m_menu);
    }
#else
    setContextMenu(m_menu);
#endif
    QIcon icon =
      QIcon::fromTheme("slickshot-tray", QIcon(GlobalValues::trayIconPath()));

#if defined(Q_OS_MACOS)
    if (currentMacOsVersion >= QOperatingSystemVersion::MacOSBigSur) {
        icon.setIsMask(true);
    }
#endif

    setIcon(icon);

#if defined(Q_OS_MACOS)
    if (currentMacOsVersion < QOperatingSystemVersion::MacOSBigSur) {
        // Because of the following issues on MacOS "Catalina":
        // https://bugreports.qt.io/browse/QTBUG-86393
        // https://developer.apple.com/forums/thread/126072
        auto trayIconActivated = [this](QSystemTrayIcon::ActivationReason r) {
            if (m_menu->isVisible()) {
                m_menu->hide();
            } else {
                m_menu->popup(QCursor::pos());
            }
        };
        connect(this, &QSystemTrayIcon::activated, this, trayIconActivated);
    }
#else
    connect(this, &TrayIcon::activated, this, [this](ActivationReason r) {
        if (r == Trigger) {
            startGuiCapture();
        }
    });
#endif

#ifdef Q_OS_WIN
    // Ensure proper removal of tray icon when program quits on Windows.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &TrayIcon::hide);
#endif

    show(); // TODO needed?

    if (ConfigHandler().showStartupLaunchMessage()) {
        showMessage(
          "SlickShot",
          QObject::tr(
            "Hello, I'm here! Click icon in the tray to take a screenshot or "
            "click with a right button to see more options."),
          icon,
          3000);
    }

    connect(ConfigHandler::getInstance(),
            &ConfigHandler::fileChanged,
            this,
            [this]() { updateCaptureActionShortcut(); });
}

TrayIcon::~TrayIcon()
{
    delete m_menu;
}

#if !defined(DISABLE_UPDATE_CHECKER)
QAction* TrayIcon::appUpdates()
{
    return m_appUpdates;
}
#endif

void TrayIcon::initMenu()
{
    m_menu = new QMenu();

    m_captureAction = new QAction(tr("&Take Screenshot"), this);

    updateCaptureActionShortcut();

    connect(m_captureAction, &QAction::triggered, this, [this]() {
#if defined(Q_OS_MACOS)
        auto currentMacOsVersion = QOperatingSystemVersion::current();
        if (currentMacOsVersion >= QOperatingSystemVersion::MacOSBigSur) {
            startGuiCapture();
        } else {
            // It seems it is not relevant for MacOS BigSur (Wait 400 ms to hide
            // the QMenu)
            QTimer::singleShot(400, this, [this]() { startGuiCapture(); });
        }
#elif defined(Q_OS_WIN)
        // Brief delay to allow tray QMenu to dismiss before desktop grab
        QTimer::singleShot(60, this, [this]() { startGuiCapture(); });
#else
        // Wait 400 ms to hide the QMenu
        QTimer::singleShot(400, this, [this]() { startGuiCapture(); });
#endif
    });
    m_launcherAction = new QAction(tr("&Open Launcher"), this);
    connect(m_launcherAction,
            &QAction::triggered,
            Flameshot::instance(),
            &Flameshot::launcher);
    auto* configAction = new QAction(tr("&Configuration"), this);
    connect(configAction,
            &QAction::triggered,
            Flameshot::instance(),
            &Flameshot::config);
    m_infoAction = new QAction(tr("&About"), this);
    connect(m_infoAction,
            &QAction::triggered,
            Flameshot::instance(),
            &Flameshot::info);

#if !defined(DISABLE_UPDATE_CHECKER)
    m_appUpdates = new QAction(tr("Check for updates"), this);
    connect(m_appUpdates,
            &QAction::triggered,
            FlameshotDaemon::instance(),
            &FlameshotDaemon::checkForUpdates);

    connect(FlameshotDaemon::instance(),
            &FlameshotDaemon::newVersionAvailable,
            this,
            [this](const QVersionNumber& version) {
                if (ConfigHandler().checkForUpdates()) {
                    QString newVersion =
                      tr("Download version %1").arg(version.toString());
                    m_appUpdates->setText(newVersion);
                    m_appUpdates->setVisible(true);

                    // hack to work around menu not updating when the text /
                    // visibility is modified Force menu refresh by removing and
                    // re-adding the action
                    m_menu->removeAction(m_appUpdates);
                    m_menu->insertAction(m_infoAction, m_appUpdates);
                }
            });
    updateCheckUpdatesMenuVisibility();
#endif

    QAction* quitAction = new QAction(tr("&Quit"), this);
    connect(quitAction, &QAction::triggered, qApp, &QCoreApplication::quit);

#ifdef ENABLE_IMGUR
    // recent screenshots
    QAction* recentAction = new QAction(tr("&Latest Uploads"), this);
    connect(recentAction,
            &QAction::triggered,
            Flameshot::instance(),
            &Flameshot::history);
#endif
    auto* openSavePathAction = new QAction(tr("&Open Save Path"), this);
    connect(openSavePathAction,
            &QAction::triggered,
            Flameshot::instance(),
            &Flameshot::openSavePath);

    m_menu->addAction(m_captureAction);
    m_menu->addAction(m_launcherAction);
    m_menu->addSeparator();
#ifdef ENABLE_IMGUR
    m_menu->addAction(recentAction);
#endif
    m_menu->addAction(openSavePathAction);
    m_menu->addSeparator();
    m_menu->addAction(configAction);
    m_menu->addSeparator();
#if !defined(DISABLE_UPDATE_CHECKER)
    m_menu->addAction(m_appUpdates);
#endif
    m_menu->addAction(m_infoAction);
    m_menu->addSeparator();
    m_menu->addAction(quitAction);
}

void TrayIcon::updateCaptureActionShortcut()
{
#if defined(Q_OS_MACOS)
    if (!m_captureAction) {
        return;
    }

    QString shortcut = ConfigHandler().shortcut("TAKE_SCREENSHOT");
    m_captureAction->setShortcut(QKeySequence(shortcut));
#endif
}

#if !defined(DISABLE_UPDATE_CHECKER)
void TrayIcon::updateCheckUpdatesMenuVisibility()
{
    if (m_appUpdates == nullptr) {
        return;
    }

    bool autoCheckEnabled = ConfigHandler().checkForUpdates();
    if (autoCheckEnabled) {
        // When auto-check is enabled, hide the menu item initially
        // It will be shown when a new version is available via a callback
        m_appUpdates->setVisible(false);
    } else {
        m_appUpdates->setVisible(true);
        m_appUpdates->setText(tr("Check for updates"));
    }
}
#endif

void TrayIcon::initScreenMenu()
{
#ifndef Q_OS_MACOS
    if (m_screenMenu == nullptr) {
        m_screenMenu = new QMenu(tr("Select Screen"), m_menu);
        QList<QAction*> actions = m_menu->actions();
        int index = actions.indexOf(m_launcherAction);
        if (index >= 0 && index + 1 < actions.size()) {
            m_menu->insertMenu(actions[index + 1], m_screenMenu);
        } else {
            m_menu->addMenu(m_screenMenu);
        }
        connect(m_menu, &QMenu::aboutToShow, this, &TrayIcon::initScreenMenu);
    }

    const QList<QScreen*> screens = QGuiApplication::screens();
    // Skip the rebuild when the screen list is unchanged: aboutToShow
    // fires on every menu open, and a hotplug storm would otherwise
    // churn QAction destruction on the GUI thread during menu display.
    // The screenAdded/screenRemoved connects remain the real trigger.
    QStringList keys;
    keys.reserve(screens.size());
    for (const QScreen* screen : screens) {
        const QRect geom = screen->geometry();
        keys << screen->name() + QStringLiteral("@") +
                  QString::number(geom.x()) + QStringLiteral(",") +
                  QString::number(geom.y()) + QStringLiteral(",") +
                  QString::number(geom.width()) + QStringLiteral("x") +
                  QString::number(geom.height());
    }
    if (keys == m_lastScreenMenuKeys) {
        return;
    }
    m_lastScreenMenuKeys = keys;

    m_screenMenu->clear();
    m_screenMenu->menuAction()->setVisible(screens.size() > 1);
    if (screens.size() <= 1) {
        return;
    }

    for (int i = 0; i < screens.size(); ++i) {
        QScreen* screen = screens[i];
        QRect geom = screen->geometry();
        QString screenDescription = tr("Monitor %1: %2 (%3x%4)")
                                      .arg(i + 1)
                                      .arg(screen->name())
                                      .arg(geom.width())
                                      .arg(geom.height());

        QAction* screenAction = m_screenMenu->addAction(screenDescription);
        // Guard the screen pointer (like CaptureLauncher): the raw pointer
        // was carried across the 60-100 ms deferral below, so unplugging
        // that monitor in the window left a dangling value whose comparison
        // in validatedScreenIndex() was meaningless. QPointer nulls itself
        // on removal, and null falls back to the cursor screen.
        const QPointer<QScreen> guardedScreen(screen);
        connect(
          screenAction, &QAction::triggered, this, [this, guardedScreen]() {
#if defined(Q_OS_WIN)
              // Wait and hide the menu
              QTimer::singleShot(60, this, [this, guardedScreen]() {
                  startGuiCaptureOnScreen(static_cast<QScreen*>(guardedScreen));
              });
#else
                    // Wait and hide the menu
                    QTimer::singleShot(100, this, [this, guardedScreen]() {
                        startGuiCaptureOnScreen(
                          static_cast<QScreen*>(guardedScreen));
                    });
#endif
          });
    }
#endif
}

void TrayIcon::startGuiCapture()
{
    CaptureWidget* widget = Flameshot::instance()->gui();
#if !defined(DISABLE_UPDATE_CHECKER)
    if (widget && FlameshotDaemon::instance()) {
        FlameshotDaemon::instance()->showUpdateNotificationIfAvailable(widget);
    }
#else
    Q_UNUSED(widget)
#endif
}

int TrayIcon::validatedScreenIndex(int screenIndex) const
{
    return (screenIndex >= 0 && screenIndex < QGuiApplication::screens().size())
             ? screenIndex
             : -1;
}

int TrayIcon::validatedScreenIndex(QScreen* screen) const
{
    if (screen == nullptr) {
        return -1;
    }
    return QGuiApplication::screens().indexOf(screen);
}

void TrayIcon::startGuiCaptureOnScreen(QScreen* screen)
{
    startGuiCaptureOnScreen(validatedScreenIndex(screen));
}

void TrayIcon::startGuiCaptureOnScreen(int screenIndex)
{
#if defined(Q_OS_WIN)
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE, 0);
#else
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
#endif
    // The index was captured when the menu item was triggered; a monitor
    // removed in the deferral window must fall back to the cursor screen
    // instead of aborting the capture.
    req.setSelectedMonitor(validatedScreenIndex(screenIndex));
    Flameshot::instance()->requestCapture(req);
}
