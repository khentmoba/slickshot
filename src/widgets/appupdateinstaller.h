#pragma once

#include "utils/appupdate.h"

#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QTemporaryDir>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProgressDialog;
class QUrl;

// Downloads and verifies the release installer, then hands it to a script that
// runs it silently after this process exits. Owns itself: it deletes itself
// once the update is abandoned.
class AppUpdateInstaller : public QObject
{
    Q_OBJECT
public:
    // Updates in place when possible, otherwise opens the release page.
    static void openUpdate(const AppUpdateInfo& info);
    // Removes stale SlickShot-update-* temp installer dirs left behind when
    // an update script was killed before it could clean up. Safe to call at
    // daemon startup: dirs younger than an hour are kept (a just-launched
    // updater script may still own them).
    static void cleanupStaleUpdateTempDirs();

    ~AppUpdateInstaller() override;

private:
    explicit AppUpdateInstaller(const AppUpdateInfo& info);

    void start();
    void downloadChecksum();
    void downloadInstaller();
    void install();
    void cleanupInstallerFile();
    void fail(const QString& message);
    QNetworkReply* get(const QUrl& url,
                       const QString& expectedFileName = QString());

    AppUpdateInfo m_info;
    QNetworkAccessManager* m_network;
    QNetworkReply* m_reply;
    QProgressDialog* m_progress;
    std::unique_ptr<QTemporaryDir> m_tempDir;
    std::unique_ptr<QFile> m_installerFile;
    QCryptographicHash m_hash;
    QString m_expectedSha256;
    QString m_installerPath;
    qint64 m_downloadedBytes;
    bool m_canceled;
    bool m_writeError;
    bool m_redirectBlocked;
    bool m_sizeExceeded;

    static QPointer<AppUpdateInstaller> s_activeInstaller;
};
