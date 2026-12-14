#include "flameshotdaemon.h"
#include "core/flameshot.h"
#include "tools/pin/pinwidget.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"
#include "utils/geometryutils.h"
#include "utils/globalvalues.h"
#include "utils/screenshotsaver.h"
#include "widgets/capture/capturewidget.h"
#include "widgets/trayicon.h"

#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QIODevice>
#include <QLayout>
#include <QMimeData>
#include <QPixmap>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QTimer>
#include <optional>
#include <thread>
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

#if defined(USE_WAYLAND_CLIPBOARD)
#include <KSystemClipboard>
#endif

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#endif

#if !defined(DISABLE_UPDATE_CHECKER)
#include "utils/appupdate.h"
#include "widgets/appupdateinstaller.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>
#endif

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
#include <QBuffer>
#include <kdsingleapplication.h>
#endif

#ifdef Q_OS_WIN
#include "core/globalshortcutfilter.h"
#include "utils/launcherutils.h"
#include "utils/windowshdrcapture.h"
#endif

namespace {
constexpr QDataStream::Version kIpcStreamVersion = QDataStream::Qt_6_0;
constexpr int kMaxIpcMessageBytes = 128 * 1024 * 1024;

// Audit: lower-bound estimate of a QPixmap's QDataStream size (uncompressed
// RGBA bytes plus a small header allowance). Checked BEFORE serializing so
// an oversize capture never pays a second full-image-sized allocation that
// is then thrown away (the receiver drops it at kMaxIpcMessageBytes anyway).
inline qint64 estimatedIpcPixmapBytes(const QPixmap& pixmap)
{
    if (pixmap.isNull()) {
        return 0;
    }
    // Division-based overflow check (portable; no __int128 on MSVC x64).
    const qint64 bytesPerPixel = 4;
    const qint64 limit = kMaxIpcMessageBytes;
    const qint64 width = pixmap.width();
    const qint64 height = pixmap.height();
    if (width <= 0 || height <= 0) {
        return 0;
    }
    if (height > limit / bytesPerPixel / width) {
        return limit + 1;
    }
    return width * height * bytesPerPixel + 4096;
}

// Audit D5: approximate retained bytes of a pin. PinWidget retains the
// full-resolution original + rotated current pixmaps regardless of
// window/zoom size, so estimate from the retained pixmaps (via
// PinWidget::retainedBytes()), NOT the widget size -- zooming out would
// otherwise collapse the estimate while gigabytes stay retained.
inline qint64 estimatedPinBytes(const QWidget* pin)
{
    if (pin == nullptr) {
        return 0;
    }
    const auto* pinWidget = qobject_cast<const PinWidget*>(pin);
    return pinWidget != nullptr ? pinWidget->retainedBytes() : 0;
}

#if defined(Q_OS_WIN)
// qAddPostRoutine takes a plain function pointer, so the HDR warm-up thread
// to join at teardown is reached through these statics (see the ctor).
std::thread* s_hdrWarmThreadToJoin = nullptr;

void joinHdrWarmThread()
{
    if (s_hdrWarmThreadToJoin != nullptr && s_hdrWarmThreadToJoin->joinable()) {
        s_hdrWarmThreadToJoin->join();
    }
}
#endif

/**
 * @brief Read a pin message written by FlameshotDaemon::createPin.
 *
 * A QPixmap loses its device pixel ratio when it goes through a QDataStream,
 * so it travels next to the pixmap and is restored here. Without it the pin is
 * laid out in device pixels and comes out too big on a scaled screen. Messages
 * from an older flameshot don't carry it, in which case the pixmap keeps the
 * ratio it was created with.
 */
bool readPin(QDataStream& stream, QPixmap& pixmap, QRect& geometry)
{
    stream >> pixmap >> geometry;
    if (stream.status() != QDataStream::Ok || pixmap.isNull()) {
        return false;
    }
    // Audit D4: defense-in-depth ONLY. This check runs AFTER Qt has
    // already deserialized (and allocated) the pixmap, so it cannot
    // prevent a hostile allocation -- it only rejects an oversize pixmap
    // Qt managed to build, keeping it out of the pin list. The real
    // bound is the 128 MB message cap enforced before decoding.
    if (estimatedIpcPixmapBytes(pixmap) > kMaxIpcMessageBytes) {
        qWarning() << "FlameshotDaemon: ignoring pin pixmap larger than "
                      "the IPC limit:"
                   << pixmap.width() << "x" << pixmap.height();
        return false;
    }
    if (!stream.atEnd()) {
        qreal devicePixelRatio = 0;
        stream >> devicePixelRatio;
        if (stream.status() == QDataStream::Ok && devicePixelRatio > 0 &&
            devicePixelRatio <= 16.0) {
            pixmap.setDevicePixelRatio(devicePixelRatio);
        }
    }
    if (!geometry.isValid() || geometry.width() <= 0 ||
        geometry.height() <= 0) {
        geometry = QRect(
          QPoint(0, 0),
          GeometryUtils::logicalSize(pixmap.size(), pixmap.devicePixelRatio()));
    }
    // Clamp the advertised geometry to the virtual desktop (mirroring the DPR
    // bounds above): a corrupt or hostile local message must not be able to
    // create a gigantic top-level window.
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    if (!desktop.isEmpty()) {
        geometry = geometry.intersected(desktop);
        if (geometry.isEmpty()) {
            geometry = QRect(desktop.topLeft(),
                             GeometryUtils::logicalSize(
                               pixmap.size(), pixmap.devicePixelRatio()));
        }
    }
    return true;
}
}

/**
 * @brief A way of accessing the flameshot daemon both from the daemon itself,
 * and from subcommands.
 *
 * The daemon is necessary in order to:
 * - Host the system tray,
 * - Listen for hotkey events that will trigger captures,
 * - Host pinned screenshot widgets,
 * - Host the clipboard on X11, where the clipboard gets lost once flameshot
 *   quits.
 *
 * If the `autoCloseIdleDaemon` option is true, the daemon will close as soon as
 * it is not needed to host pinned screenshots and the clipboard.
 *
 * Both the daemon and non-daemon flameshot processes use the same public API,
 * which is implemented as static methods. In the daemon process, this class is
 * also instantiated as a singleton, so it can listen to D-Bus calls via the
 * sigslot mechanism. The instantiation is done by calling `start` (this must be
 * done only in the daemon process). Any instance (as opposed to static) members
 * can only be used if the current process is a daemon.
 *
 * @note The daemon will be automatically launched where necessary, via D-Bus.
 * This applies only to Linux.
 */
FlameshotDaemon::FlameshotDaemon()
  : m_persist(false)
  , m_hostingClipboard(false)
  , m_trayIcon(nullptr)
#if !defined(DISABLE_UPDATE_CHECKER)
  , m_appLatestVersion(
      GlobalValues::versionNumberString(QStringLiteral(APP_VERSION)))
  , m_showManualCheckAppUpdateStatus(false)
  , m_networkCheckUpdates(nullptr)
  , m_updateCheckTimer(nullptr)
#endif
{
    connect(
      QApplication::clipboard(), &QClipboard::dataChanged, this, [this]() {
          // Counting signals is unreliable: replacing content we already own
          // can emit several notifications (old data dropped, new data set),
          // which used to make the daemon quit on the second copy.
          if (!m_hostingClipboard || ownsClipboard()) {
              return;
          }
          m_hostingClipboard = false;
          quitIfIdle();
      });

    m_persist = !ConfigHandler().autoCloseIdleDaemon();
    connect(ConfigHandler::getInstance(),
            &ConfigHandler::fileChanged,
            this,
            [this]() {
                ConfigHandler config;
                enableTrayIcon(!config.disabledTrayIcon());
                m_persist = !config.autoCloseIdleDaemon();
            });

#if defined(Q_OS_WIN)
    // Sweep stale "Open With" temp screenshots left behind by earlier runs.
    QTimer::singleShot(5000, this, []() {
        launcherutils::cleanupStaleOpenWithFiles(
          launcherutils::openWithTempDir());
        // Same for updater temp installers whose script died mid-update.
        AppUpdateInstaller::cleanupStaleUpdateTempDirs();
    });
    // Pre-warm the HDR desktop duplication so the first capture doesn't
    // pay its up-to-500 ms frame wait on the hotkey path (the CaptureWidget
    // ctor grabs synchronously). Warm every screen, not just the primary:
    // the first capture on a secondary HDR monitor would otherwise still
    // pay the warm-up cost. Runs on a worker thread so the first-touch wait
    // (up to 500 ms per HDR monitor) never freezes the tray/UI. The screens
    // are copied into QPointer guards so an unplug during warm-up cannot
    // leave the worker dereferencing a freed QScreen. The daemon is leaked
    // (start() never deletes it) and quit paths use qApp->quit()/exit(), so
    // the destructor never runs on quit: join the worker from a
    // qAddPostRoutine instead, which runs during app teardown on both paths.
    // qAddPostRoutine takes a plain function, so the thread to join is kept
    // in statics; the daemon outlives the event loop, so the pointer stays
    // valid. The destructor still joins as a backstop if it ever runs.
    s_hdrWarmThreadToJoin = &m_hdrWarmThread;
    qAddPostRoutine(joinHdrWarmThread);
    QTimer::singleShot(5000, this, [this]() {
        // Snapshot POD HMONITOR handles on the GUI thread and warm by handle
        // on the worker: QPointer<QScreen> is not thread-safe, so handing
        // guards to the worker raced screen destruction during unplug.
        QList<HMONITOR> monitors;
        for (QScreen* screen : QGuiApplication::screens()) {
            if (HMONITOR handle = WindowsHdrCapture::monitorHandleFor(screen)) {
                monitors.append(handle);
            }
        }
        if (m_hdrWarmThread.joinable()) {
            m_hdrWarmThread.join();
        }
        m_hdrWarmThread = std::thread([monitors]() {
            for (HMONITOR monitor : monitors) {
                if (monitor) {
                    WindowsHdrCapture::warmUpMonitor(monitor);
                }
            }
        });
    });
#endif

#if !defined(DISABLE_UPDATE_CHECKER)
    // Defer the initial update check so startup does not initialize the
    // network/TLS stack before the app is ready to capture.
    if (ConfigHandler().checkForUpdates()) {
        QTimer::singleShot(5000, this, [this]() {
            if (ConfigHandler().checkForUpdates()) {
                getLatestAvailableVersion();
            }
        });
    }
#endif
}

FlameshotDaemon::~FlameshotDaemon()
{
#if defined(Q_OS_WIN)
    // Backstop join for the HDR warm-up worker: the normal quit path never
    // destroys this leaked singleton, so the ctor's qAddPostRoutine is the
    // one that runs. Joining an already-joined thread is a no-op here.
    if (m_hdrWarmThread.joinable()) {
        m_hdrWarmThread.join();
    }
#endif
}

void FlameshotDaemon::start()
{
    if (!m_instance) {
        m_instance = new FlameshotDaemon();
        // Tray icon needs FlameshotDaemon::instance() to be non-null
        m_instance->initTrayIcon();
        qApp->setQuitOnLastWindowClosed(false);
    }
}

void FlameshotDaemon::createPin(const QPixmap& capture, QRect geometry)
{
    if (capture.isNull()) {
        qWarning() << "FlameshotDaemon: refusing to pin a null capture";
        return;
    }
    if (instance()) {
        instance()->attachPin(capture, geometry);
        return;
    }

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    if (estimatedIpcPixmapBytes(capture) > kMaxIpcMessageBytes) {
        // Audit: guard before serializing (see estimatedIpcPixmapBytes).
        qWarning()
          << "FlameshotDaemon: attachPin message exceeds IPC size limit - "
             "falling back to local pin";
        createLocalPin(capture, geometry);
        return;
    }
    auto kdsa = KDSingleApplication(QStringLiteral("org.flameshot.Flameshot"));
    // Audit: never send as the primary instance, and decide that BEFORE
    // serializing. With no resident daemon this transient kdsa IS the
    // primary, sendMessage() is a secondary-only API (upstream asserts
    // !isPrimaryInstance()), and its message would be discarded on
    // destruction -- so the full uncompressed pixmap serialization
    // (tens of MB at 4K) was pure waste on the normal Windows CLI path.
    // The Linux branch below already documents avoiding exactly this.
    if (kdsa.isPrimaryInstance()) {
        createLocalPin(capture, geometry);
        return;
    }
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(kIpcStreamVersion);
    stream << QStringLiteral("attachPin") << capture << geometry
           << capture.devicePixelRatio();
    // The receiver drops messages over kMaxIpcMessageBytes (see
    // messageReceivedFromSecondaryInstance), so an oversize capture must
    // never be reported as sent: fall back to a local pin instead.
    if (data.size() > kMaxIpcMessageBytes) {
        qWarning()
          << "FlameshotDaemon: attachPin message exceeds IPC size limit ("
          << data.size() << " bytes) - falling back to local pin";
    } else if (kdsa.sendMessage(data)) {
        return;
    }
    createLocalPin(capture, geometry);
#else
    // The daemon-side receiver silently drops messages over
    // kMaxIpcMessageBytes, and a one-shot process exits on captureTaken
    // long before an async DBus reply/timeout completes, so the callback
    // alone does not guarantee the pin shows. Create the pin locally
    // (this process already does for GUI-process pins via
    // instance()->attachPin, and a local pin keeps the process alive via
    // hasLocalPins()); the daemon copy is redundant, so skip the IPC
    // entirely -- including the previous unconditional QDataStream
    // serialization of the full pixmap into `data`, which was built and
    // thrown away on every Linux pin (up to ~132 MB at 4K DPR-2).
    createLocalPin(capture, geometry);
#endif
}

bool FlameshotDaemon::copyToClipboard(const QPixmap& capture,
                                      const QByteArray& pngBytes)
{
    if (instance()) {
        return instance()->attachScreenshotToClipboard(
          capture, pngBytes, false);
    }
    // No local instance: the IPC/local paths below cannot reuse the
    // bytes (the receiver needs the pixmap; the local fallback writes
    // through saveToClipboard()), so delegate to the pixmap-only entry.
    return copyToClipboard(capture);
}

bool FlameshotDaemon::copyToClipboard(const QPixmap& capture)
{
    if (instance()) {
        return instance()->attachScreenshotToClipboard(capture);
    }

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    if (estimatedIpcPixmapBytes(capture) > kMaxIpcMessageBytes) {
        // Audit: guard before serializing (see estimatedIpcPixmapBytes);
        // fall through to the local clipboard write below.
        qWarning() << "FlameshotDaemon: clipboard message exceeds IPC size "
                      "limit - falling back to local clipboard";
        return saveToClipboard(capture);
    }
    auto kdsa = KDSingleApplication(QStringLiteral("org.flameshot.Flameshot"));
    // Audit: decide the primary-instance question BEFORE serializing
    // (see createPin). With no resident daemon this transient kdsa IS
    // primary, sendMessage() is secondary-only, and its "success"
    // would discard the message -- so the full pixmap serialization
    // was pure waste on the normal Windows CLI path.
    if (kdsa.isPrimaryInstance()) {
        return saveToClipboard(capture);
    }
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(kIpcStreamVersion);
    stream << QStringLiteral("attachScreenshotToClipboard") << capture
           << capture.devicePixelRatio();
    // The receiver drops messages over kMaxIpcMessageBytes (see
    // messageReceivedFromSecondaryInstance), so an oversize capture must
    // never report success here: fall through to the local clipboard
    // write below instead of silently losing the screenshot.
    if (data.size() > kMaxIpcMessageBytes) {
        qWarning() << "FlameshotDaemon: clipboard message exceeds IPC size "
                      "limit ("
                   << data.size()
                   << " bytes) - falling back to local "
                      "clipboard";
    } else if (kdsa.sendMessage(data)) {
        return true;
    }
    // Windows CLI subcommands never start the daemon, so there may be no
    // receiver for the message. The Windows clipboard survives this process,
    // so set it here instead of silently dropping the capture.
    return saveToClipboard(capture);
#else
    // This runs in the capture-widget destructor (exportCapture), so a
    // blocking DBus call froze window teardown / one-shot CLI exit for up
    // to 5 s on a wedged daemon: the local write below stays the immediate
    // answer. It is NOT the whole answer on X11, where the clipboard dies
    // with this process -- the daemon exists to host it ("the daemon is
    // necessary in order to ... host the clipboard on X11"). So when a
    // daemon is registered, also hand it the capture async (the old
    // shape): it re-sets the clipboard as owner and keeps hosting after
    // we exit. The registration probe itself is synchronous, so it is
    // null-guarded and timeout-bounded (interface() timeout; a wedged bus
    // must not stall teardown again). The QDataStream serialization is
    // paid only in that case (and skipped for oversize captures the
    // receiver would drop); with no daemon registered there is no
    // receiver and nothing to serialize. The callback must not write
    // again on failure: the local write has already covered the fallback,
    // and re-writing would duplicate its notification/file side effects.
    // Direct blocking call with an explicit timeout instead of
    // QDBusConnectionInterface::isServiceRegistered: interface() returns
    // the connection-shared singleton, so setTimeout() on it would mutate
    // every later bus call in the process (systemnotification, portal
    // probe). Null-guarded: interface() can be null when unconnected.
    // Audit (perf): this synchronous probe ran on EVERY copy, so a wedged
    // bus stalled teardown up to 2 s per capture. Memoize the verdict for
    // the process lifetime: a one-shot CLI copies once anyway, and a
    // long-lived daemon that IS the registered service is already known
    // (instance() above short-circuits there, and this path is unreachable
    // when it exists). Failure also sticks -- retrying a timed-out probe
    // on the next capture only re-pays the stall; the local write remains
    // the fallback either way.
    static std::optional<bool> s_daemonRegistered;
    if (!s_daemonRegistered.has_value()) {
        bool registered = false;
        const QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected() && bus.interface() != nullptr) {
            const QDBusMessage reply =
              bus.call(QDBusMessage::createMethodCall(
                         QStringLiteral("org.freedesktop.DBus"),
                         QStringLiteral("/org/freedesktop/DBus"),
                         QStringLiteral("org.freedesktop.DBus"),
                         QStringLiteral("IsServiceRegistered"))
                         << QStringLiteral("org.flameshot.Flameshot"),
                       QDBus::Block,
                       2000);
            if (reply.type() == QDBusMessage::ReplyMessage) {
                registered = reply.arguments().value(0).toBool();
            } else {
                // Error/timeout degrades to local-only; on X11 that means
                // the clipboard dies with this process, so say why.
                qWarning() << "FlameshotDaemon: daemon registration probe "
                              "failed: "
                           << reply.errorMessage() << " - local clipboard only";
            }
        }
        s_daemonRegistered = registered;
    }
    const bool daemonRegistered = s_daemonRegistered.value_or(false);
    if (daemonRegistered &&
        estimatedIpcPixmapBytes(capture) <= kMaxIpcMessageBytes) {
        QByteArray data;
        QDataStream stream(&data, QIODevice::WriteOnly);
        stream.setVersion(kIpcStreamVersion);
        stream << capture << capture.devicePixelRatio();
        if (data.size() <= kMaxIpcMessageBytes) {
            QDBusMessage m =
              createMethodCall(QStringLiteral("attachScreenshotToClipboard"));
            m << data;
            callAsync(m, [](bool ok) {
                if (!ok) {
                    qWarning()
                      << "FlameshotDaemon: attachScreenshotToClipboard "
                         "failed (local clipboard already set)";
                }
            });
        } else {
            qWarning() << "FlameshotDaemon: clipboard message exceeds IPC "
                          "size limit ("
                       << data.size() << " bytes) - local clipboard only";
        }
    }
    return saveToClipboard(capture);
#endif
}

void FlameshotDaemon::copyToClipboard(const QString& text,
                                      const QString& notification)
{
    if (instance()) {
        instance()->attachTextToClipboard(text, notification);
        return;
    }

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    auto kdsa = KDSingleApplication(QStringLiteral("org.flameshot.Flameshot"));
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(kIpcStreamVersion);
    stream << QStringLiteral("attachTextToClipboard") << text << notification;
    // Never send as the primary instance (see copyToClipboard above): with
    // no resident daemon this transient kdsa is the primary and the
    // message would be discarded on its destruction.
    if (!kdsa.isPrimaryInstance() && kdsa.sendMessage(data)) {
        return;
    }
    // No resident daemon to receive the message - set the clipboard locally.
    if (!notification.isEmpty()) {
        AbstractLogger::info() << notification;
    }
    QApplication::clipboard()->setText(text);
#else
    auto m = createMethodCall(QStringLiteral("attachTextToClipboard"));
    m << text << notification;
    // Mirror the pixmap path above: write the local clipboard
    // synchronously first, then hand off to the daemon asynchronously. A
    // one-shot process exits via captureTaken (qApp->exit) before an async
    // error reply or the 2 s timeout can fire, so a callback-only fallback
    // would silently lose the text when no daemon is registered. The
    // callback therefore only logs; it must not write again (that would
    // duplicate the notification side effects).
    QApplication::clipboard()->setText(text);
    if (!notification.isEmpty()) {
        AbstractLogger::info() << notification;
    }
    callAsync(m, [](bool ok) {
        if (!ok) {
            qWarning() << "FlameshotDaemon: attachTextToClipboard failed "
                          "(local clipboard already set)";
        }
    });
#endif
}

/**
 * @brief Is this instance of flameshot hosting any windows as a daemon?
 */
bool FlameshotDaemon::isThisInstanceHostingWidgets()
{
    return instance() && !instance()->m_widgets.isEmpty();
}

bool FlameshotDaemon::hasLocalPins()
{
    return !s_localPins.isEmpty();
}

qint64 FlameshotDaemon::retainedPinBytes(const QList<QWidget*>& pins)
{
    qint64 total = 0;
    for (QWidget* pin : pins) {
        total += estimatedPinBytes(pin);
    }
    return total;
}

void FlameshotDaemon::evictOldestPins(QList<QWidget*>& pins,
                                      qint64 incomingBytes,
                                      QObject* destroyedReceiver)
{
    // Audit: evict oldest (deleteLater, never a synchronous delete under
    // a running modal menu) until there is room for one more pin of
    // @p incomingBytes under BOTH the count cap and the byte budget.
    // removeFirst() takes the evicted pin out of accounting now; its
    // destroyed() handler's removeOne() then no-ops.
    // Audit (L1): disconnect with the receiver the list's pins actually
    // connected with -- daemon pins (m_widgets) use @p this, local pins
    // (s_localPins) use qApp. The old qApp-only disconnect leaked the
    // daemon pins' handlers past eviction (benign today, fragile if
    // eviction ever empties the list without a successor landing).
    while (!pins.isEmpty() &&
           (pins.size() >= kMaxPins ||
            retainedPinBytes(pins) + incomingBytes > kMaxPinBytes)) {
        QWidget* oldest = pins.constFirst();
        pins.removeFirst();
        if (oldest != nullptr) {
            QObject::disconnect(
              oldest, &QObject::destroyed, destroyedReceiver, nullptr);
            oldest->deleteLater();
        }
    }
}

void FlameshotDaemon::createLocalPin(const QPixmap& capture, QRect geometry)
{
    if (capture.isNull()) {
        qWarning() << "FlameshotDaemon: refusing to create a local pin from a "
                      "null capture";
        return;
    }
    // Cap concurrent pins (see kMaxPins + kMaxPinBytes): evict oldest
    // until under both caps, making room for the new pin.
    evictOldestPins(s_localPins,
                    estimatedIpcPixmapBytes(capture) > 0
                      ? estimatedIpcPixmapBytes(capture) * 2
                      : 0,
                    qApp);
    auto* pin = new PinWidget(capture, geometry);
    s_localPins.append(pin);
    QObject::connect(
      pin, &QObject::destroyed, qApp, [pin]() { s_localPins.removeOne(pin); });
    pin->show();
    pin->activateWindow();
}

void FlameshotDaemon::sendTrayNotification(const QString& text,
                                           const QString& title,
                                           const int timeout)
{
    if (m_trayIcon) {
        m_trayIcon->showMessage(
          title, text, QIcon(GlobalValues::iconPath()), timeout);
    }
}

#if !defined(DISABLE_UPDATE_CHECKER)
void FlameshotDaemon::showUpdateNotificationIfAvailable(CaptureWidget* widget)
{
    if (!widget || m_appLatestUrl.isEmpty() || m_appLatestVersion.isEmpty()) {
        return;
    }
    const QVersionNumber latestVersion =
      QVersionNumber::fromString(m_appLatestVersion);
    const QVersionNumber ignoredVersion =
      QVersionNumber::fromString(ConfigHandler().ignoreUpdateToVersion());
    if (Flameshot::instance()->getVersion() < latestVersion &&
        (ignoredVersion.isNull() || ignoredVersion < latestVersion)) {
        widget->showAppUpdateNotification(latestUpdateInfo());
    }
}

void FlameshotDaemon::getLatestAvailableVersion()
{
    // This features is required for MacOS and Windows user and for Linux users
    // who installed SlickShot not from the repository.
    QNetworkRequest requestCheckUpdates(QUrl(FLAMESHOT_APP_VERSION_URL));
    requestCheckUpdates.setTransferTimeout(30000);
    requestCheckUpdates.setAttribute(
      QNetworkRequest::RedirectPolicyAttribute,
      QNetworkRequest::UserVerifiedRedirectPolicy);
    if (nullptr == m_networkCheckUpdates) {
        m_networkCheckUpdates = new QNetworkAccessManager(this);
        connect(m_networkCheckUpdates,
                &QNetworkAccessManager::finished,
                this,
                &FlameshotDaemon::handleReplyCheckUpdates);
    }
    if (m_updateCheckInFlight) {
        // A check is already running: coalesce into it so concurrent manual
        // and automatic checks cannot race on the manual-status flag.
        return;
    }
    m_updateCheckInFlight = true;
    QNetworkReply* reply = m_networkCheckUpdates->get(requestCheckUpdates);
    // Audit: bound the buffered response during download, not only after
    // it finishes. Qt buffers the whole body in memory before finished;
    // a fast oversized response (compromised/misbehaving endpoint,
    // captive-portal junk) otherwise grows daemon memory well past the
    // cap enforced in handleReplyCheckUpdates. Abort once the cap is
    // exceeded; the finished handler then reports a failed check.
    constexpr qint64 kUpdateCheckMaxBytes = 1024 * 1024;
    connect(reply, &QNetworkReply::readyRead, reply, [reply]() {
        if (reply->bytesAvailable() > kUpdateCheckMaxBytes) {
            reply->abort();
        }
    });
    // Audit R7: reuse the shared AppUpdate trust policy instead of an
    // inline copy that was looser (no trailing-slash boundary).
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& url) {
        if (AppUpdate::isTrustedRedirectUrl(url)) {
            emit reply->redirectAllowed();
        } else {
            reply->abort();
        }
    });

    // Re-check every 24 hours. Reuses one timer across manual checks.
    if (!m_updateCheckTimer) {
        m_updateCheckTimer = new QTimer(this);
        m_updateCheckTimer->setInterval(1000 * 60 * 60 * 24);
        connect(m_updateCheckTimer, &QTimer::timeout, this, [this]() {
            if (ConfigHandler().checkForUpdates()) {
                getLatestAvailableVersion();
            }
        });
    }
    if (!m_updateCheckTimer->isActive()) {
        m_updateCheckTimer->start();
    }
}

AppUpdateInfo FlameshotDaemon::latestUpdateInfo() const
{
    return { m_appLatestVersion,
             m_appLatestUrl,
             m_appLatestInstallerUrl,
             m_appLatestChecksumUrl };
}

void FlameshotDaemon::checkForUpdates()
{
    const bool autoCheckEnabled = ConfigHandler().checkForUpdates();

    if (autoCheckEnabled && !m_appLatestUrl.isEmpty()) {
        const QVersionNumber latestVersion =
          QVersionNumber::fromString(m_appLatestVersion);
        if (Flameshot::instance()->getVersion() < latestVersion) {
            AppUpdateInstaller::openUpdate(latestUpdateInfo());
            return;
        }
    }

    m_showManualCheckAppUpdateStatus = true;
    getLatestAvailableVersion();
}
#endif

/**
 * @brief Return the daemon instance.
 *
 * If this instance of flameshot is the daemon, a singleton instance of
 * `FlameshotDaemon` is returned. As a side effect`start` will called if it
 * wasn't called earlier. If this instance of flameshot is not the daemon,
 * `nullptr` is returned.
 *
 * This strategy is used because the daemon needs to receive signals from D-Bus,
 * for which an instance of a `QObject` is required. The singleton serves as
 * that object.
 */
FlameshotDaemon* FlameshotDaemon::instance()
{
    // Because we don't use DBus on MacOS, each instance of flameshot is its own
    // mini-daemon, responsible for hosting its own persistent widgets (e.g.
    // pins).
#if defined(Q_OS_MACOS)
    start();
#endif
    return m_instance;
}

/**
 * @brief Quit the daemon if it has nothing to do and the 'persist' flag is not
 * set.
 */
void FlameshotDaemon::quitIfIdle()
{
    if (m_persist) {
        return;
    }
    if (!m_hostingClipboard && m_widgets.isEmpty()) {
        qApp->exit(E_OK);
    }
}

/**
 * @brief Does this daemon still own the clipboard contents?
 */
bool FlameshotDaemon::ownsClipboard() const
{
    if (QApplication::clipboard()->ownsClipboard()) {
        return true;
    }
#if defined(USE_WAYLAND_CLIPBOARD)
    // Images are set through KSystemClipboard on Wayland, which QClipboard
    // doesn't report as owned. Recognize our data by the marker format that
    // saveToClipboardMime() adds.
    if (QGuiApplication::platformName() == QLatin1String("wayland")) {
        const QMimeData* data =
          KSystemClipboard::instance()->mimeData(QClipboard::Clipboard);
        return data &&
               data->hasFormat(QStringLiteral("x-kde-force-image-copy"));
    }
#endif
    return false;
}

// SERVICE METHODS

void FlameshotDaemon::attachPin(const QPixmap& pixmap, QRect geometry)
{
    if (pixmap.isNull()) {
        qWarning()
          << "FlameshotDaemon: refusing to pin a null capture (attachPin)";
        return;
    }
    // Cap concurrent pins (see kMaxPins + kMaxPinBytes): evict oldest
    // until under both caps. deleteLater (never a synchronous delete):
    // an IPC pin can arrive re-entrantly while the oldest pin's modal
    // context menu is on the stack, and deleting it under its own
    // member function would crash. removeFirst() here takes the
    // evicted pin out of accounting now; its destroyed() handler's
    // removeOne() then no-ops.
    evictOldestPins(m_widgets,
                    estimatedIpcPixmapBytes(pixmap) > 0
                      ? estimatedIpcPixmapBytes(pixmap) * 2
                      : 0,
                    this);
    auto* pinWidget = new PinWidget(pixmap, geometry);
    m_widgets.append(pinWidget);
    connect(pinWidget, &QObject::destroyed, this, [=, this]() {
        m_widgets.removeOne(pinWidget);
        quitIfIdle();
    });

    pinWidget->show();
    pinWidget->activateWindow();
}

CaptureRequest FlameshotDaemon::buildEditPinRequest(const PinWidget& existing)
{
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
    req.addTask(CaptureRequest::PIN);

    QRect contentsRect = existing.geometry();
    if (const QLayout* layout = existing.layout()) {
        contentsRect = contentsRect.marginsRemoved(layout->contentsMargins());
    }
    req.setInitialSelection(contentsRect);

    const auto screens = QGuiApplication::screens();
    QScreen* targetScreen = QGuiApplication::screenAt(contentsRect.center());
    if (!targetScreen) {
        targetScreen = existing.screen();
    }
    if (targetScreen) {
        const int monitorIndex = screens.indexOf(targetScreen);
        if (monitorIndex >= 0) {
            req.setSelectedMonitor(monitorIndex);
        }
    }

    return req;
}

void FlameshotDaemon::editPin(PinWidget& existing)
{
    Flameshot* flameshot = Flameshot::instance();
    CaptureWidget* capture = flameshot->gui(buildEditPinRequest(existing));
    if (!capture) {
        return;
    }

    QPointer<PinWidget> pinPtr(&existing);
    QObject::connect(flameshot, &Flameshot::captureTaken, capture, [pinPtr]() {
        if (pinPtr) {
            pinPtr->close();
        }
    });
}

bool FlameshotDaemon::attachScreenshotToClipboard(const QPixmap& pixmap,
                                                  const QByteArray& pngBytes,
                                                  bool remoteReceiver)
{
    QClipboard* clipboard = QApplication::clipboard();
    clipboard->blockSignals(true);
    // Audit (P2/D6): the local-instance path reuses the export's
    // pool-encoded bytes (saveToClipboardBytes). The remote receiver
    // forwards them too, but no in-tree IPC sender streams the bytes
    // (both receivers use the pixmap-only overload), so remote copies
    // re-encode as before -- correct output, no cross-process reuse.
    const bool ok = remoteReceiver ? writeCaptureToClipboard(pixmap, pngBytes)
                                   : saveToClipboardBytes(pixmap, pngBytes);
    clipboard->blockSignals(false);
    if (ok) {
        m_hostingClipboard = true;
    }
    return ok;
}

bool FlameshotDaemon::attachScreenshotToClipboard(const QPixmap& pixmap,
                                                  bool remoteReceiver)
{
    QClipboard* clipboard = QApplication::clipboard();
    clipboard->blockSignals(true);
    // Tail ownership (notification + save-after-copy file) by caller origin:
    // - remoteReceiver (DBus QByteArray receiver): the sender already ran
    //   full saveToClipboard() locally -> write only, or the tail runs
    //   twice (duplicate notification, renumbered duplicate file).
    // - instance path / KDSA receiver: this side owns the tail -> full
    //   saveToClipboard() (the KDSA sender returns after sendMessage
    //   without running the tail itself).
    const bool ok = remoteReceiver ? writeCaptureToClipboard(pixmap)
                                   : saveToClipboard(pixmap);
    clipboard->blockSignals(false);
    // Claim ownership only when the copy actually landed; otherwise the
    // idle-auto-close daemon would linger believing it hosts the clipboard.
    // A failed re-copy must not drop a previous claim either: the clipboard
    // still holds the earlier, still-owned image. (Merged with the audit
    // fix that cleared the flag on failure: claim-on-success subsumes it --
    // on failure the flag keeps its previous value, and quitIfIdle() runs
    // through the dataChanged path when ownership is actually lost.)
    if (ok) {
        m_hostingClipboard = true;
    }
    return ok;
}

// D-BUS / KDSingleApplication METHODS

void FlameshotDaemon::attachPin(const QByteArray& data)
{
    if (data.isEmpty() || data.size() > kMaxIpcMessageBytes) {
        qWarning() << "FlameshotDaemon: ignoring pin message with invalid "
                      "size:"
                   << data.size();
        return;
    }
    QDataStream stream(data);
    stream.setVersion(kIpcStreamVersion);
    QPixmap pixmap;
    QRect geometry;

    if (readPin(stream, pixmap, geometry)) {
        attachPin(pixmap, geometry);
    }
}

void FlameshotDaemon::attachScreenshotToClipboard(const QByteArray& screenshot)
{
    if (screenshot.isEmpty() || screenshot.size() > kMaxIpcMessageBytes) {
        qWarning()
          << "FlameshotDaemon: ignoring clipboard message with invalid size:"
          << screenshot.size();
        return;
    }
    QDataStream stream(screenshot);
    stream.setVersion(kIpcStreamVersion);
    QPixmap p;
    stream >> p;
    // A QPixmap loses its device pixel ratio when streamed (see readPin);
    // restore it when a newer sender included it, mirroring readPin so
    // older senders without the trailing value still work.
    if (stream.status() == QDataStream::Ok && !p.isNull() && !stream.atEnd()) {
        qreal devicePixelRatio = 0;
        stream >> devicePixelRatio;
        if (stream.status() == QDataStream::Ok && devicePixelRatio > 0 &&
            devicePixelRatio <= 16.0) {
            p.setDevicePixelRatio(devicePixelRatio);
        }
    }

    if (stream.status() == QDataStream::Ok && !p.isNull()) {
        // Remote receiver: the sender already ran saveToClipboard()'s
        // tail locally before this async handoff, so write only.
        attachScreenshotToClipboard(p, /*remoteReceiver=*/true);
    }
}

void FlameshotDaemon::attachTextToClipboard(const QString& text,
                                            const QString& notification,
                                            bool remoteReceiver)
{
    // Must send notification before clipboard modification on linux.
    // remoteReceiver (DBus): the sender already logged it locally, so skip
    // or the user gets two popups for one copy.
    if (!remoteReceiver && !notification.isEmpty()) {
        AbstractLogger::info() << notification;
    }

    QClipboard* clipboard = QApplication::clipboard();

    clipboard->blockSignals(true);
    clipboard->setText(text);
    clipboard->blockSignals(false);
    // Audit: claim ownership only after verifying the text landed (mirrors
    // the image path). The old code set the flag before setText, so a
    // rejected write left the daemon believing it hosted a clipboard it
    // never owned.
    if (clipboard->text() == text) {
        m_hostingClipboard = true;
    } else {
        qWarning() << "FlameshotDaemon: attachTextToClipboard could not "
                      "verify clipboard text was set";
    }
}

void FlameshotDaemon::initTrayIcon()
{
    if (!ConfigHandler().disabledTrayIcon()) {
        enableTrayIcon(true);
    }
#if defined(Q_OS_WIN)
    GlobalShortcutFilter* nativeFilter = new GlobalShortcutFilter(this);
    qApp->installNativeEventFilter(nativeFilter);
#endif
}

void FlameshotDaemon::enableTrayIcon(bool enable)
{
    if (enable) {
        if (m_trayIcon == nullptr) {
            m_trayIcon = new TrayIcon();
        } else {
            m_trayIcon->show();
            return;
        }
    } else if (m_trayIcon) {
        m_trayIcon->hide();
    }
}

#if !defined(DISABLE_UPDATE_CHECKER)
void FlameshotDaemon::handleReplyCheckUpdates(QNetworkReply* reply)
{
    reply->deleteLater();
    m_updateCheckInFlight = false;

    if (!ConfigHandler().checkForUpdates() &&
        !m_showManualCheckAppUpdateStatus) {
        return;
    }

    if (reply->error() == QNetworkReply::NoError) {
        constexpr qint64 kMaxReleaseJsonBytes = 1024 * 1024;
        const QByteArray payload = reply->read(kMaxReleaseJsonBytes + 1);
        if (payload.size() > kMaxReleaseJsonBytes) {
            qWarning() << "Update check response exceeded size limit.";
            m_showManualCheckAppUpdateStatus = false;
            return;
        }
        QJsonDocument response = QJsonDocument::fromJson(payload);
        QJsonObject json = response.object();
        const AppUpdateInfo release = AppUpdate::releaseInfo(json);
        m_appLatestVersion = release.version;

        QVersionNumber appLatestVersion =
          QVersionNumber::fromString(m_appLatestVersion);
        if (Flameshot::instance()->getVersion() < appLatestVersion) {
            emit newVersionAvailable(appLatestVersion);
            m_appLatestUrl = release.pageUrl;
            m_appLatestInstallerUrl = release.installerUrl;
            m_appLatestChecksumUrl = release.checksumUrl;
            if (m_showManualCheckAppUpdateStatus) {
                AppUpdateInstaller::openUpdate(latestUpdateInfo());
            }
        } else {
            m_appLatestUrl.clear();
            m_appLatestInstallerUrl.clear();
            m_appLatestChecksumUrl.clear();
            if (m_showManualCheckAppUpdateStatus) {
                sendTrayNotification(tr("You have the latest version"),
                                     QStringLiteral("SlickShot"));
            }
        }
    } else {
        qWarning() << "Failed to get information about the latest version. "
                   << reply->errorString();
        if (m_showManualCheckAppUpdateStatus) {
            if (FlameshotDaemon::instance()) {
                FlameshotDaemon::instance()->sendTrayNotification(
                  tr("Failed to get information about the latest version."),
                  QStringLiteral("SlickShot"));
            }
        }
    }
    m_showManualCheckAppUpdateStatus = false;
}
#endif

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
QDBusMessage FlameshotDaemon::createMethodCall(const QString& method)
{
    QDBusMessage m =
      QDBusMessage::createMethodCall(QStringLiteral("org.flameshot.Flameshot"),
                                     QStringLiteral("/"),
                                     QLatin1String(""),
                                     method);
    return m;
}

bool FlameshotDaemon::checkDBusConnection(const QDBusConnection& connection)
{
    if (!connection.isConnected()) {
        AbstractLogger::error() << tr("Unable to connect via DBus");
        return false;
    }
    return true;
}

QDBusMessage FlameshotDaemon::call(const QDBusMessage& m)
{
    QDBusConnection sessionBus = QDBusConnection::sessionBus();
    if (!checkDBusConnection(sessionBus)) {
        // No session bus: report an error reply so callers fall back
        // locally instead of the whole app exiting mid-copy.
        return QDBusMessage::createError(
          QStringLiteral("org.freedesktop.DBus.Error.Disconnected"),
          QStringLiteral("No DBus session bus connection"));
    }
    // Bounded wait: a wedged daemon must not hang the caller forever.
    // Timeout is reported as an ErrorMessage, which callers already fall
    // back from (copyToClipboard/createPin).
    return sessionBus.call(m, QDBus::Block, 5000);
}

void FlameshotDaemon::callAsync(const QDBusMessage& m,
                                std::function<void(bool)> onFinished)
{
    QDBusConnection sessionBus = QDBusConnection::sessionBus();
    if (!checkDBusConnection(sessionBus)) {
        // No session bus: fail through the callback so the caller's local
        // fallback runs instead of exiting the app from a copy operation.
        onFinished(false);
        return;
    }
    // Non-blocking send: a wedged daemon must not freeze the capture
    // widget destructor / one-shot CLI exit (previously up to 5 s of
    // blocked UI thread). The reply watcher reports success/error; a
    // 2 s timer synthesizes a timeout so the caller's local fallback
    // runs instead of waiting forever.
    QDBusPendingCall pending = sessionBus.asyncCall(m);
    auto* watcher = new QDBusPendingCallWatcher(pending);
    auto* timer = new QTimer(watcher);
    timer->setSingleShot(true);
    timer->start(2000);
    // shared_ptr guard: both queued lambdas (reply / timeout) capture
    // the flag, and the losing one may run after the winner already
    // finished — a raw `new bool` + delete there was a use-after-free.
    // Disconnect both signals on finish as well so no further queued
    // invocation can arrive.
    auto done = std::make_shared<bool>(false);
    auto finish = [onFinished, watcher, timer, done](bool ok) {
        if (*done) {
            return;
        }
        *done = true;
        QObject::disconnect(watcher, nullptr, watcher, nullptr);
        QObject::disconnect(timer, nullptr, watcher, nullptr);
        timer->stop();
        watcher->deleteLater();
        onFinished(ok);
    };
    // Qt 6.4 - 6.9 (Ubuntu CI floor): finished() emits the watcher
    // itself, and QDBusPendingCallWatcher derives from QDBusPendingCall,
    // so isError() answers directly on it. Taking a QDBusPendingCall
    // parameter fails the connect static-assert (the signal is
    // incompatible), and there is no pendingCall() accessor.
    QObject::connect(
      watcher,
      &QDBusPendingCallWatcher::finished,
      watcher,
      [finish, watcher](QDBusPendingCallWatcher* w) { finish(!w->isError()); });
    QObject::connect(
      timer, &QTimer::timeout, watcher, [finish]() { finish(false); });
}
#endif

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
void FlameshotDaemon::messageReceivedFromSecondaryInstance(
  const QByteArray& message)
{
    if (message.isEmpty() || message.size() > kMaxIpcMessageBytes) {
        qWarning() << "Ignoring IPC message with invalid size:"
                   << message.size();
        return;
    }

    // Stream from the received buffer in place: `message` is a parameter
    // owned by this slot, so the old `messageCopy` was a second full-size
    // copy of every clipboard payload before the QDataStream even read it.
    QBuffer buffer(const_cast<QByteArray*>(&message));
    buffer.open(QIODevice::ReadOnly);
    QDataStream stream(&buffer);
    stream.setVersion(kIpcStreamVersion);
    QString methodCall;
    stream >> methodCall;
    if (stream.status() != QDataStream::Ok) {
        qWarning() << "Failed to decode IPC method name from second instance.";
        return;
    }

    if (methodCall == QStringLiteral("attachPin")) {
        QPixmap capture;
        QRect geometry;
        if (readPin(stream, capture, geometry)) {
            if (auto* daemon = FlameshotDaemon::instance()) {
                daemon->attachPin(capture, geometry);
            }
        } else {
            qWarning()
              << "Received invalid \"attachPin\" from second instance.";
        }
    } else if (methodCall == QStringLiteral("attachScreenshotToClipboard")) {
        QPixmap capture;
        stream >> capture;
        // Audit D4: defense-in-depth only -- runs after deserialization
        // allocated the pixmap, so it cannot prevent allocation; it only
        // rejects an oversize pixmap Qt managed to build (mirrors readPin).
        if (stream.status() == QDataStream::Ok && !capture.isNull() &&
            estimatedIpcPixmapBytes(capture) > kMaxIpcMessageBytes) {
            qWarning() << "Ignoring clipboard pixmap larger than the IPC "
                          "limit:"
                       << capture.width() << "x" << capture.height();
            return;
        }
        // A QPixmap loses its device pixel ratio when streamed (see readPin);
        // restore it when a newer sender included it, mirroring readPin so
        // older senders without the trailing value still work.
        if (stream.status() == QDataStream::Ok && !capture.isNull() &&
            !stream.atEnd()) {
            qreal devicePixelRatio = 0;
            stream >> devicePixelRatio;
            if (stream.status() == QDataStream::Ok && devicePixelRatio > 0 &&
                devicePixelRatio <= 16.0) {
                capture.setDevicePixelRatio(devicePixelRatio);
            }
        }
        if (stream.status() == QDataStream::Ok && !capture.isNull()) {
            if (auto* daemon = FlameshotDaemon::instance()) {
                daemon->attachScreenshotToClipboard(capture);
            }
        } else {
            qWarning() << "Received \"attachScreenshotToClipboard\" from "
                          "second instance, but pixmap is empty or corrupt!";
        }
    } else if (methodCall == (QStringLiteral("attachTextToClipboard"))) {
        QString text;
        QString notification;
        stream >> text >> notification;
        if (stream.status() == QDataStream::Ok && !text.isEmpty()) {
            if (auto* daemon = FlameshotDaemon::instance()) {
                daemon->attachTextToClipboard(text, notification);
            }
        } else {
            qWarning() << "Received \"attachTextToClipboard\" from second "
                          "instance, but text is empty or corrupt!";
        }
    } else if (methodCall == QStringLiteral("requestCapture") ||
               methodCall == QStringLiteral("gui")) {
        Flameshot::instance()->requestCapture(
          CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
    } else {
        qWarning() << "Received unknown message from second instance:"
                   << methodCall;
    }
}
#endif

// STATIC ATTRIBUTES
FlameshotDaemon* FlameshotDaemon::m_instance = nullptr;
QList<QWidget*> FlameshotDaemon::s_localPins;
