#pragma once

#include <QByteArray>
#include <QObject>

#include <thread>

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
#include <QtDBus/QDBusAbstractAdaptor>
#endif

class QPixmap;
class QRect;
#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
class QDBusPendingCallWatcher;
#endif
class QWidget;
class QDBusMessage;
class QDBusConnection;
class TrayIcon;
class CaptureRequest;
class CaptureWidget;
class PinWidget;

#if !defined(DISABLE_UPDATE_CHECKER)
class QNetworkAccessManager;
class QNetworkReply;
class QVersionNumber;
class QTimer;
struct AppUpdateInfo;
#endif

class FlameshotDaemon : public QObject
{
    Q_OBJECT
public:
    static void start();
    static FlameshotDaemon* instance();
    static void createPin(const QPixmap& capture, QRect geometry);
    static CaptureRequest buildEditPinRequest(const PinWidget& existing);
    static void editPin(PinWidget& pinned);
    static bool copyToClipboard(const QPixmap& capture);
    // Bytes-aware variant: when a daemon instance is local, the copy tail
    // (save-after-copy file) reuses the caller's already-encoded PNG bytes
    // instead of re-encoding. The IPC path ignores the bytes (it must
    // serialize the pixmap for the receiver).
    static bool copyToClipboard(const QPixmap& capture,
                                const QByteArray& pngBytes);
    static void copyToClipboard(const QString& text,
                                const QString& notification = "");
    static bool isThisInstanceHostingWidgets();
    static bool hasLocalPins();
    static void createLocalPin(const QPixmap& capture, QRect geometry);

    void sendTrayNotification(
      const QString& text,
      const QString& title = QStringLiteral("SlickShot Info"),
      const int timeout = 5000);

#if defined(USE_KDSINGLEAPPLICATION) &&                                        \
  (defined(Q_OS_MACOS) || defined(Q_OS_WIN))
public slots:
    void messageReceivedFromSecondaryInstance(const QByteArray& message);
#endif

#if !defined(DISABLE_UPDATE_CHECKER)
public:
    void showUpdateNotificationIfAvailable(CaptureWidget* widget);
    AppUpdateInfo latestUpdateInfo() const;

public slots:
    void checkForUpdates();
    void getLatestAvailableVersion();

private slots:
    void handleReplyCheckUpdates(QNetworkReply* reply);

signals:
    void newVersionAvailable(QVersionNumber version);
#endif

private:
    // Bounds simultaneous pins: each retains its original + current
    // pixmap (two full buffers once rotated), so an uncapped list of
    // full-screen pins can grow the tray process to GB-scale resident
    // set. Beyond the cap the oldest pin is closed (WA_DeleteOnClose
    // destroys it and the destroyed() connection leaves the list).
    // Audit: the count cap alone does not bound bytes -- 25 full-screen
    // 4K@200% pins (with rotated copies) can retain gigabytes -- so a
    // byte budget on the same oldest-first eviction applies as well.
    static constexpr int kMaxPins = 25;
    static constexpr qint64 kMaxPinBytes = 256 * 1024 * 1024;

    FlameshotDaemon();
    ~FlameshotDaemon() override;
    void quitIfIdle();
    bool ownsClipboard() const;
    void attachPin(const QPixmap& pixmap, QRect geometry);
    // remoteReceiver=true (the DBus QByteArray receiver): the sender
    // already ran saveToClipboard()'s notification/save-after-copy tail
    // locally, so this side writes only. false (instance path, KDSA
    // receiver): this side owns the tail and runs full saveToClipboard().
    bool attachScreenshotToClipboard(const QPixmap& pixmap,
                                     bool remoteReceiver = false);
    bool attachScreenshotToClipboard(const QPixmap& pixmap,
                                     const QByteArray& pngBytes,
                                     bool remoteReceiver);

    void attachPin(const QByteArray& data);
    void attachScreenshotToClipboard(const QByteArray& screenshot);
    // remoteReceiver=true (the DBus receiver on Linux): the sender already
    // set the local clipboard and logged the notification (see
    // copyToClipboard), so this side writes only — logging again would
    // duplicate the desktop notification. false (instance path, KDSA
    // receiver): this side owns the notification.
    void attachTextToClipboard(const QString& text,
                               const QString& notification,
                               bool remoteReceiver = false);

    void initTrayIcon();
    void enableTrayIcon(bool enable);
    // Audit: approximate retained bytes of the pins in @p pins (each
    // PinWidget holds original + current full-resolution pixmaps), so
    // the byte budget above can evict oldest past it. Size is taken
    // before rotation, so a rotated pin still counts once per buffer.
    static qint64 retainedPinBytes(const QList<QWidget*>& pins);
    // Evicts oldest pins (deleteLater, never synchronous delete under a
    // running modal menu) until @p pins is under both the count cap and
    // the byte budget, making room for one more pin of @p incomingBytes.
    // @p destroyedReceiver is the receiver the list's pins connected
    // their destroyed() handler with: qApp for local pins (s_localPins),
    // this for daemon pins (m_widgets) -- audit L1.
    static void evictOldestPins(QList<QWidget*>& pins,
                                qint64 incomingBytes,
                                QObject* destroyedReceiver);

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    static QDBusMessage createMethodCall(const QString& method);
    // True when connected. Callers must fall back locally on false; this
    // must never exit the app, since it runs inside copy operations.
    static bool checkDBusConnection(const QDBusConnection& connection);
    // Returns the reply so callers can check for errors instead of
    // discarding them (D1: the old void version hid every failure).
    static QDBusMessage call(const QDBusMessage& m);
    // Async DBus send with a bounded reply wait: the previous blocking
    // call froze exportCapture() (capture-widget destructor) for up to
    // 5 s on a wedged daemon. The fallback still runs (locally) on
    // timeout/error, in the watcher callback.
    static void callAsync(const QDBusMessage& m,
                          std::function<void(bool ok)> onFinished);
#endif

    bool m_persist;
    bool m_hostingClipboard;
    QList<QWidget*> m_widgets;
    TrayIcon* m_trayIcon;
#if defined(Q_OS_WIN)
    // HDR duplication warm-up worker (see the ctor timer). The daemon is
    // leaked and never destroyed on quit, so the join runs from a
    // qAddPostRoutine registered in the ctor; this destructor only joins
    // as a backstop.
    std::thread m_hdrWarmThread;
#endif

#if !defined(DISABLE_UPDATE_CHECKER)
    QString m_appLatestUrl;
    QString m_appLatestVersion;
    QString m_appLatestInstallerUrl;
    QString m_appLatestChecksumUrl;
    bool m_showManualCheckAppUpdateStatus{ false };
    bool m_updateCheckInFlight{ false };
    QNetworkAccessManager* m_networkCheckUpdates{ nullptr };
    QTimer* m_updateCheckTimer{ nullptr };
#endif

    static FlameshotDaemon* m_instance;
    static QList<QWidget*> s_localPins;

#if !(defined(Q_OS_MACOS) || defined(Q_OS_WIN))
    friend class FlameshotDBusAdapter;
#endif
};
