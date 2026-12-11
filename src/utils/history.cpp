#include "history.h"
#include "utils/confighandler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

History::History()
{
    // Get cache history path
    ConfigHandler config;
#ifdef Q_OS_WIN
    m_historyPath =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
      "/history/";
#else
    QString cachepath = QProcessEnvironment::systemEnvironment().value(
      "XDG_CACHE_HOME", QDir::homePath() + "/.cache");
    m_historyPath = cachepath + "/flameshot/history/";
#endif

    // Check if directory for history exists and create if doesn't
    QDir dir = QDir(m_historyPath);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
}

const QString& History::path()
{
    return m_historyPath;
}

void History::save(const QPixmap& pixmap, const QString& fileName)
{
    if (pixmap.isNull() || fileName.isEmpty() ||
        fileName == QLatin1String(".") || fileName == QLatin1String("..") ||
        fileName.contains(QLatin1Char('/')) ||
        fileName.contains(QLatin1Char('\\')) ||
        QFileInfo(fileName).fileName() != fileName) {
        return;
    }

    // scale preview only in local disk
    QPixmap pixmapScaled = QPixmap(pixmap);
    // Audit: int cross-products overflow for very large images; widen.
    if (static_cast<qint64>(pixmap.height()) *
          HISTORYPIXMAP_MAX_PREVIEW_WIDTH >=
        static_cast<qint64>(pixmap.width()) *
          HISTORYPIXMAP_MAX_PREVIEW_HEIGHT) {
        pixmapScaled = pixmap.scaledToHeight(HISTORYPIXMAP_MAX_PREVIEW_HEIGHT,
                                             Qt::SmoothTransformation);
    } else {
        pixmapScaled = pixmap.scaledToWidth(HISTORYPIXMAP_MAX_PREVIEW_WIDTH,
                                            Qt::SmoothTransformation);
    }

    // save preview atomically
    QSaveFile file(path() + fileName);
    if (file.open(QIODevice::WriteOnly)) {
        if (pixmapScaled.save(&file, "PNG")) {
            file.commit();
        } else {
            file.cancelWriting();
        }
    }

    history();
}

const QList<QString>& History::history()
{
    QDir directory(path());
    QStringList images = directory.entryList(QStringList() << "*.png"
                                                           << "*.PNG",
                                             QDir::Files,
                                             QDir::Time);
    int cnt = 0;
    int max = ConfigHandler().uploadHistoryMax();
    m_thumbs.clear();
    for (const auto& fileName : images) {
        if (++cnt <= max) {
            m_thumbs.append(fileName);
        } else {
            QFile file(path() + fileName);
            file.remove();
        }
    }
    return m_thumbs;
}

const HistoryFileName& History::unpackFileName(const QString& fileNamePacked)
{
    int nPathIndex = fileNamePacked.lastIndexOf("/");
    QString packed =
      (nPathIndex == -1) ? fileNamePacked : fileNamePacked.mid(nPathIndex + 1);

    // Packed form: type[-token]-file. The file portion may itself contain
    // '-' (user-chosen names), which the old split-on-'-' mishandled by
    // silently truncating at the first dash. Take type/token from the
    // front and keep the remainder — dashes included — as the file name,
    // mirroring packFileName() below.
    m_unpackedFileName.type = QString();
    m_unpackedFileName.token = QString();
    m_unpackedFileName.file = packed;

    const int firstDash = packed.indexOf(QLatin1Char('-'));
    if (firstDash <= 0) {
        return m_unpackedFileName;
    }
    const QString type = packed.left(firstDash);
    const QString rest = packed.mid(firstDash + 1);
    const int secondDash = rest.indexOf(QLatin1Char('-'));
    if (secondDash < 0) {
        // type-file (no token)
        m_unpackedFileName.type = type;
        m_unpackedFileName.file = rest;
    } else {
        // type-token-file; the file keeps any further dashes.
        m_unpackedFileName.type = type;
        m_unpackedFileName.token = rest.left(secondDash);
        m_unpackedFileName.file = rest.mid(secondDash + 1);
    }
    return m_unpackedFileName;
}

const QString& History::packFileName(const QString& storageType,
                                     const QString& deleteToken,
                                     const QString& fileName)
{
    m_packedFileName = fileName;
    if (storageType.length() > 0) {
        if (deleteToken.length() > 0) {
            m_packedFileName =
              storageType + "-" + deleteToken + "-" + m_packedFileName;
        } else {
            m_packedFileName = storageType + "-" + m_packedFileName;
        }
    }
    return m_packedFileName;
}
