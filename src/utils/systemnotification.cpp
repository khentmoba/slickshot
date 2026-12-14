#include "systemnotification.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"

#include <QApplication>
#include <QDateTime>
#include <QMutex>
#include <QMutexLocker>
#include <QUrl>
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#else
#include "core/flameshotdaemon.h"
#endif

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
namespace {
// Audit (P1): the DBus interface used to be rebuilt per notification --
// a fresh QDBusInterface plus a synchronous isServiceRegistered() probe
// on every "capture saved" (and a log line on every miss). With a wedged
// or absent bus that probe could stall the GUI thread for the DBus
// timeout after each capture. Cache a successfully probed interface for
// the process and keep only the per-message validity check. The
// interface is parented to a heap QObject that lives for the process; the
// session bus connection it references is a process-lifetime singleton.
// Audit (review D2): a missing service at first use must not be cached
// forever -- a long-lived daemon would then never notify again once the
// service appears. A null result is re-probed, throttled to once per
// minute, and warned about only once.
// Audit (review D5): the statics below are guarded by a mutex -- a future
// off-thread log call must not race the probe (double-probe/double-warn,
// torn timestamp). The probe itself runs under the lock; it is throttled
// and happens at most once per process thereafter.
QDBusInterface* cachedNotificationInterface()
{
    static QMutex mutex;
    QMutexLocker locker(&mutex);
    static QDBusInterface* iface = nullptr;
    static qint64 lastProbeMs = 0;
    static bool warned = false;
    if (iface != nullptr) {
        return iface;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastProbeMs != 0 && now - lastProbeMs < 60'000) {
        return nullptr;
    }
    lastProbeMs = now;
    auto bus = QDBusConnection::sessionBus();
    auto* connectionInterface = bus.interface();
    const QString service = QStringLiteral("org.freedesktop.Notifications");
    if (connectionInterface != nullptr &&
        connectionInterface->isServiceRegistered(service)) {
        iface =
          new QDBusInterface(service,
                             QStringLiteral("/org/freedesktop/Notifications"),
                             QStringLiteral("org.freedesktop.Notifications"),
                             bus);
        return iface;
    }
    if (!warned) {
        warned = true;
        AbstractLogger::warning(AbstractLogger::Stderr |
                                AbstractLogger::LogFile)
          << SystemNotification::tr(
               "No DBus System Notification service found");
    }
    return nullptr;
}
} // namespace
#endif

// work-around for snap, which cannot install icons into
// the system folder, so instead the absolute path to the
// icon (saved somewhere in /snap/flameshot/...) is passed
#ifndef FLAMESHOT_ICON
#define FLAMESHOT_ICON "flameshot"
#endif

SystemNotification::SystemNotification(QObject* parent)
  : QObject(parent)
  , m_interface(nullptr)
{
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    // Audit (P1): borrow the process-cached interface instead of probing
    // and constructing per message (see cachedNotificationInterface()).
    // The config gate is re-checked per message in sendMessage(), so
    // toggling notifications off still takes effect immediately.
    m_interface = cachedNotificationInterface();
#endif
}

void SystemNotification::sendMessage(const QString& text,
                                     const QString& savePath)
{
    sendMessage(text, tr("SlickShot Info"), savePath);
}

void SystemNotification::sendMessage(const QString& text,
                                     const QString& title,
                                     const QString& savePath,
                                     const int timeout)
{
    if (!ConfigHandler().showDesktopNotification()) {
        return;
    }

#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    FlameshotDaemon* daemon = FlameshotDaemon::instance();
    if (!daemon) {
        return;
    }
    QMetaObject::invokeMethod(
      daemon,
      [daemon, text, title, timeout]() {
          // The call is queued to avoid recursive static initialization of
          // Flameshot and ConfigHandler, and captured by value so the
          // notification object cannot outlive this call.
          daemon->sendTrayNotification(text, title, timeout);
      },
      Qt::QueuedConnection);
#else
    if (nullptr != m_interface && m_interface->isValid()) {
        QList<QVariant> args;
        QVariantMap hintsMap;
        if (!savePath.isEmpty()) {
            QUrl fullPath = QUrl::fromLocalFile(savePath);
            // allows the notification to be dragged and dropped
            hintsMap[QStringLiteral("x-kde-urls")] =
              QStringList({ fullPath.toString() });
        }

        args << (qAppName())                 // appname
             << static_cast<unsigned int>(0) // id
             << FLAMESHOT_ICON               // icon
             << title                        // summary
             << text                         // body
             << QStringList()                // actions
             << hintsMap                     // hints
             << timeout;                     // timeout
        // Fire-and-forget: an asynchronous call never blocks the event loop,
        // even when no notification daemon is registered on the session bus
        // (e.g. bare startx / tiling WM sessions). The previous synchronous
        // callWithArgumentList stalled the main thread for the QtDBus reply
        // timeout (~25s) after every capture, freezing further captures until
        // it returned.
        if (m_interface != nullptr) {
            m_interface->asyncCallWithArgumentList(QStringLiteral("Notify"),
                                                   args);
        }
    }
#endif
}
