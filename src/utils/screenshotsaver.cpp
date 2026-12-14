// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "screenshotsaver.h"
#include "core/flameshotdaemon.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"
#include "utils/desktopinfo.h"
#include "utils/filenamehandler.h"
#include "utils/globalvalues.h"

#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPixmap>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryFile>

#include <cstring>
#include <string>

#if defined(Q_OS_UNIX)
#include <cerrno>
#include <unistd.h>
#endif

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if USE_WAYLAND_CLIPBOARD
#include <KSystemClipboard>
#endif

#include "widgets/capture/capturewidget.h"
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <qimagewriter.h>
#include <qmimedatabase.h>
#if defined(Q_OS_MACOS)
#include <QUtiMimeConverter>

namespace {
// Qt has no native pasteboard mapping for image/png or image/jpeg, so it
// publishes them under com.trolltech.anymime.*, which only Qt apps can read.
// This converter exposes the encoded bytes as public.png / public.jpeg.
class EncodedImageUtiConverter : public QUtiMimeConverter
{
public:
    QString utiForMime(const QString& mime) const override
    {
        if (mime == QLatin1String("image/png")) {
            return QStringLiteral("public.png");
        }
        if (mime == QLatin1String("image/jpeg")) {
            return QStringLiteral("public.jpeg");
        }
        return {};
    }

    QString mimeForUti(const QString& uti) const override
    {
        if (uti == QLatin1String("public.png")) {
            return QStringLiteral("image/png");
        }
        if (uti == QLatin1String("public.jpeg")) {
            return QStringLiteral("image/jpeg");
        }
        return {};
    }

    QList<QByteArray> convertFromMime(const QString& mime,
                                      const QVariant& data,
                                      const QString& uti) const override
    {
        if (!canConvert(mime, uti)) {
            return {};
        }
        return { data.toByteArray() };
    }

    QVariant convertToMime(const QString& mime,
                           const QList<QByteArray>& data,
                           const QString& uti) const override
    {
        if (!canConvert(mime, uti) || data.isEmpty()) {
            return {};
        }
        return data.first();
    }
};

// Converters must be created after QGuiApplication; the instance registers
// itself globally and lives for the rest of the process.
void ensureEncodedImageUtiConverter()
{
    static EncodedImageUtiConverter converter;
}
} // namespace
#endif

namespace {
// Create the missing directories of `filePath`, as the filename pattern may
// place the capture in subdirectories of the save directory
bool createParentDirectories(const QString& filePath)
{
    QString dirPath = QFileInfo(filePath).absolutePath();
    if (QDir().mkpath(dirPath)) {
        return true;
    }
    AbstractLogger::error()
      << QObject::tr("Error trying to save as ") + filePath + ": " +
           QObject::tr("Unable to create directory ") + dirPath;
    return false;
}

// Audit D8: move a failed-save partial file off its final user-visible
// name. QFile::rename does not overwrite an existing file on Windows, so
// probe for a free hidden name instead of using a fixed one (a second
// failure for the same target would otherwise leave the partial behind).
void demotePartialFile(const QString& targetPath)
{
    const QFileInfo info(targetPath);
    const QString dir = info.absolutePath();
    const QString base = info.fileName();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const QString suffix =
          attempt == 0 ? QString() : QStringLiteral("-%1").arg(attempt);
        const QString hidden = dir + QStringLiteral("/.slickshot-") + base +
                               suffix + QStringLiteral(".tmp");
        if (QFile::exists(hidden)) {
            continue;
        }
        if (QFile::rename(targetPath, hidden)) {
            return;
        }
    }
    qWarning() << "ScreenshotSaver: partial file remains at" << targetPath;
}

// Whether already-encoded bytes may stand in for encoding `capture` at
// `fmt`. Audit (D1): the caller's deferred buffer can carry PNG or JPEG
// depending on the task mix (raw forces PNG; a JPEG clipboard defers
// JPEG; the resolved save format may differ again), so the bytes
// themselves are sniffed -- never trusted by claimed format alone.
// Any other format must go through the capture encode below.
bool bytesMatchFormat(const QByteArray& fmt, const QByteArray& bytes)
{
    if (fmt == "png") {
        return bytes.startsWith("\x89PNG");
    }
    if (fmt == "jpg" || fmt == "jpeg") {
        return bytes.startsWith("\xFF\xD8\xFF");
    }
    return false;
}

// Audit (M1): publish an encoded temp file at a final name atomically and
// without overwriting, so a crash mid-publish can never leave a partial
// capture at the user-visible name. Returns:
//   Published  - the temp now lives at finalPath (caller owns cleanup)
//   Taken      - finalPath already exists; caller renumbers and retries
//   Unsupported- no no-replace publish exists on this platform, or the
//                publish failed transiently (sharing/access denied, e.g.
//                AV scanning the temp); caller falls back to the
//                held-open exclusive-create copy
//   Failed     - a real error; @p errorString is set
enum class PublishResult
{
    Published,
    Taken,
    Unsupported,
    Failed
};

#if defined(Q_OS_WIN)
PublishResult publishNoReplace(const QString& tempPath,
                               const QString& finalPath,
                               QString& errorString)
{
    const std::wstring tempWide =
      QFileInfo(tempPath).absoluteFilePath().toStdWString();
    const std::wstring finalWide =
      QFileInfo(finalPath).absoluteFilePath().toStdWString();
    // MOVEFILE_WRITE_THROUGH without REPLACE_EXISTING: a taken name fails
    // with ERROR_ALREADY_EXISTS (documented no-overwrite semantics), so the
    // rename-retry loop renumbers -- unlike QFile::rename/link, which the
    // concurrent-claims test caught overwriting on this Qt/Windows build.
    if (::MoveFileExW(
          tempWide.c_str(), finalWide.c_str(), MOVEFILE_WRITE_THROUGH)) {
        return PublishResult::Published;
    }
    const DWORD error = ::GetLastError();
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
        return PublishResult::Taken;
    }
    // Audit (D5): transient sharing/access failures (AV scanning the temp
    // file is the common case) must not fail the save outright -- the
    // held-open copy fallback opens the temp read-only and can usually
    // proceed where the rename could not.
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED ||
        error == ERROR_LOCK_VIOLATION) {
        return PublishResult::Unsupported;
    }
    errorString =
      QObject::tr("Unable to publish screenshot: %1")
        .arg(QString::fromWCharArray([&] {
            LPWSTR buffer = nullptr;
            const DWORD length = ::FormatMessageW(
              FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                FORMAT_MESSAGE_IGNORE_INSERTS,
              nullptr,
              error,
              MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
              reinterpret_cast<LPWSTR>(&buffer),
              0,
              nullptr);
            std::wstring message(buffer != nullptr && length > 0
                                   ? static_cast<const wchar_t*>(buffer)
                                   : L"unknown error");
            if (buffer != nullptr) {
                ::LocalFree(buffer);
            }
            return message;
        }()
                                       .c_str()));
    return PublishResult::Failed;
}
#elif defined(Q_OS_UNIX)
PublishResult publishNoReplace(const QString& tempPath,
                               const QString& finalPath,
                               QString& errorString)
{
    // link()+unlink() is the atomic no-replace publish on POSIX: the final
    // name appears fully formed or not at all, and EEXIST maps to the
    // renumber-retry loop.
    const QByteArray tempUtf8 = QFileInfo(tempPath).absoluteFilePath().toUtf8();
    const QByteArray finalUtf8 =
      QFileInfo(finalPath).absoluteFilePath().toUtf8();
    if (::link(tempUtf8.constData(), finalUtf8.constData()) == 0) {
        QFile::remove(tempPath);
        return PublishResult::Published;
    }
    const int savedErrno = errno;
    if (savedErrno == EEXIST) {
        return PublishResult::Taken;
    }
    // Audit (D5): EPERM/EXDEV/EACCES (e.g. hard links unsupported on the
    // target filesystem) fall back to the held-open copy instead of
    // failing the save outright.
    if (savedErrno == EPERM || savedErrno == EACCES || savedErrno == EXDEV) {
        return PublishResult::Unsupported;
    }
    errorString = QObject::tr("Unable to publish screenshot: %1")
                    .arg(QString::fromUtf8(std::strerror(savedErrno)));
    return PublishResult::Failed;
}
#else
PublishResult publishNoReplace(const QString&, const QString&, QString&)
{
    return PublishResult::Unsupported;
}
#endif

bool saveCaptureAtomically(const QPixmap& capture,
                           const QString& filePath,
                           int jpegQuality,
                           QString& errorString,
                           QString* resolvedPath = nullptr,
                           bool allowRenumber = true,
                           const QByteArray& preEncodedBytes = {},
                           const QByteArray& configuredExtension = {})
{
    // Audit (D2/D11 + B3): claim the final name atomically, so two
    // automatic captures in the same pattern-second cannot both target
    // it. The old probe-only claim deleted the placeholder before the
    // QSaveFile commit, so two racers could both see Claimed and the
    // second commit silently overwrote the first. The auto-save path
    // below holds an exclusive-create handle open across the write
    // (encode to memory first) and renumbers on EEXIST. A real failure
    // (missing parent, permission) is reported as itself, never as a
    // name collision. The dialog branch passes allowRenumber=false:
    // the user explicitly confirmed that path (including overwrite), so
    // replace it as confirmed instead of silently renumbering.
    const QString ext = QFileInfo(filePath).suffix().toLower();
    QByteArray fmt = ext.toLatin1();
    if (fmt.isEmpty() || !QImageWriter::supportedImageFormats().contains(fmt)) {
        // Audit: an explicit unsupported suffix (e.g. "shot.txt") used to
        // keep its name while receiving PNG bytes from this fallback.
        // Reject it at the save site instead so the caller can report the
        // real problem rather than writing a misnamed file.
        if (!ext.isEmpty()) {
            errorString =
              QObject::tr("Unsupported file extension: %1").arg(ext);
            return false;
        }
        // Audit: callers pass the extension they already read through
        // their local ConfigHandler; only a direct caller that did not
        // (empty here) pays for a fresh temporary read.
        const QByteArray configuredFmt =
          configuredExtension.isEmpty()
            ? ConfigHandler().saveAsFileExtension().toLower().toLatin1()
            : configuredExtension;
        fmt = !configuredFmt.isEmpty() &&
                  QImageWriter::supportedImageFormats().contains(configuredFmt)
                ? configuredFmt
                : QByteArrayLiteral("png");
    }
    const char* format = fmt.constData();

    if (!allowRenumber) {
        // Dialog path: the user confirmed this exact path (overwrite
        // included). QSaveFile gives the same atomic replace the old
        // code relied on.
        if (resolvedPath != nullptr) {
            *resolvedPath = filePath;
        }
        QSaveFile file(filePath);
        if (!file.open(QIODevice::WriteOnly)) {
            errorString = file.errorString();
            return false;
        }
        const bool encoded =
          (!preEncodedBytes.isEmpty() && bytesMatchFormat(fmt, preEncodedBytes))
            ? file.write(preEncodedBytes) == preEncodedBytes.size()
            : ((fmt == "jpg" || fmt == "jpeg")
                 ? capture.save(&file, format, jpegQuality)
                 : capture.save(&file, format));
        if (!encoded) {
            if (file.error() != QFileDevice::NoError) {
                errorString = file.errorString();
            }
            file.cancelWriting();
            return false;
        }
        if (!file.commit()) {
            errorString = file.errorString();
            return false;
        }
        return true;
    }

    // Auto-save path (B3 + R2): encode into a temp file in the same
    // directory, then publish it under the final name. Streaming
    // straight into the exclusively-created final file meant a crash,
    // power loss, or network-share stall mid-encode left a truncated
    // PNG at the final name (and watchers could read the partial file).
    // The temp file keeps the no-RAM-buffer property (the encode streams
    // to disk) while never exposing a partial capture at the final name.
    //
    // Publishing is an atomic no-replace rename (audit M1): on Windows
    // MoveFileExW without REPLACE_EXISTING -- a taken name fails with
    // ERROR_ALREADY_EXISTS, which renumbers and retries; on POSIX
    // link()+unlink() (EEXIST -> renumber). Unlike the previous
    // held-open-copy publish, a crash can no longer leave a file growing
    // at the final name: the name appears fully formed or not at all.
    // QFile::rename/link were tried and rejected with evidence (the
    // concurrent-claims test showed both overwriting a taken name on
    // this Qt/Windows build); MoveFileExW's documented no-overwrite
    // semantics are different and are re-verified by that same test.
    // The held-open exclusive-create copy remains only as the fallback
    // for platforms with no no-replace rename.
    const QFileInfo targetInfo(filePath);
    const QString dirPath = targetInfo.absolutePath().isEmpty()
                              ? QStringLiteral(".")
                              : targetInfo.absolutePath();
    QString tempPath;
    {
        // Create the temp file and KEEP it open across the encode:
        // encode into this open handle, flush, then close before linking.
        // (An earlier revision closed the block-scope QTemporaryFile
        // before encoding and reopened by path, which published an
        // empty capture.)
        QTemporaryFile temp(dirPath + QStringLiteral("/.slickshot-XXXXXX.tmp"));
        temp.setAutoRemove(false);
        if (!temp.open()) {
            errorString = temp.errorString();
            return false;
        }
        tempPath = temp.fileName();
        const bool encoded =
          (!preEncodedBytes.isEmpty() && bytesMatchFormat(fmt, preEncodedBytes))
            ? temp.write(preEncodedBytes) == preEncodedBytes.size()
            : ((fmt == "jpg" || fmt == "jpeg")
                 ? capture.save(&temp, format, jpegQuality)
                 : capture.save(&temp, format));
        const bool flushed = encoded && temp.flush();
        const QFileDevice::FileError encodeError = temp.error();
        temp.close();
        if (!flushed || encodeError != QFileDevice::NoError) {
            if (encodeError != QFileDevice::NoError) {
                errorString = temp.errorString();
            } else if (!encoded) {
                errorString = QObject::tr("Failed to encode screenshot");
            }
            QFile::remove(tempPath);
            return false;
        }
    }
    struct TempFileGuard
    {
        QString path;
        bool dismissed = false;
        ~TempFileGuard()
        {
            if (!dismissed && !QFile::remove(path)) {
                // Audit: a locked temp would accumulate silently; the
                // stale-temp sweep at startup reclaims it later.
                qWarning() << "ScreenshotSaver: could not remove stale temp"
                           << path;
            }
        }
    } tempGuard{ tempPath, false };

    QString targetPath = filePath;
    for (int attempt = 0; attempt < 16; ++attempt) {
        // Audit (M1): atomic no-replace publish first (see the note above).
        QString publishError;
        const PublishResult published =
          publishNoReplace(tempPath, targetPath, publishError);
        if (published == PublishResult::Published) {
            tempGuard.dismissed = true; // the rename consumed the temp
            if (resolvedPath != nullptr) {
                *resolvedPath = targetPath;
            }
            return true;
        }
        if (published == PublishResult::Taken) {
            targetPath = FileNameHandler().properScreenshotPath(targetPath);
            if (targetPath.isEmpty()) {
                errorString =
                  QObject::tr("Unable to reserve a unique filename");
                return false;
            }
            continue;
        }
        if (published == PublishResult::Failed) {
            errorString = publishError;
            return false;
        }
        // Fallback only (no no-replace rename on this platform): claim the
        // final name with an exclusive create and HOLD the handle open
        // across the copy, so the name cannot be taken by a racer.
        QFile claimed(targetPath);
        if (!claimed.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (claimed.error() == QFileDevice::OpenError &&
                QFileInfo::exists(targetPath)) {
                targetPath = FileNameHandler().properScreenshotPath(targetPath);
                if (targetPath.isEmpty()) {
                    errorString =
                      QObject::tr("Unable to reserve a unique filename");
                    return false;
                }
                continue;
            }
            errorString = claimed.errorString();
            return false;
        }
        QFile tempFile(tempPath);
        if (!tempFile.open(QIODevice::ReadOnly)) {
            errorString = tempFile.errorString();
            claimed.close();
            if (!QFile::remove(targetPath)) {
                demotePartialFile(targetPath);
            }
            return false;
        }
        bool copied = true;
        char buffer[64 * 1024];
        while (true) {
            const qint64 read = tempFile.read(buffer, sizeof(buffer));
            if (read < 0) {
                copied = false;
                break;
            }
            if (read == 0) {
                break;
            }
            if (claimed.write(buffer, read) != read) {
                copied = false;
                break;
            }
        }
        const bool flushed = copied && claimed.flush();
        const QFileDevice::FileError copyError = claimed.error();
        tempFile.close();
        claimed.close();
        if (!flushed || copyError != QFileDevice::NoError) {
            if (copyError != QFileDevice::NoError) {
                errorString = claimed.errorString();
            } else {
                errorString = QObject::tr("Failed to encode screenshot");
            }
            if (!QFile::remove(targetPath)) {
                demotePartialFile(targetPath);
            }
            return false;
        }
        tempGuard.dismissed = QFile::remove(tempPath);
        if (resolvedPath != nullptr) {
            *resolvedPath = targetPath;
        }
        return true;
    }
    errorString = QObject::tr("Unable to reserve a unique filename");
    return false;
}
} // namespace

namespace {
// Audit: sweep stale ".slickshot-*.tmp" leftovers from failed/interrupted
// saves (locked files, crashes). Only files older than an hour are
// removed, so a concurrent save in another process is never disturbed.
void sweepStaleScreenshotTemps(const QString& dirPath)
{
    const QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }
    const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(-3600);
    const QFileInfoList entries =
      dir.entryInfoList(QStringList{ QStringLiteral(".slickshot-*.tmp") },
                        QDir::Files | QDir::Hidden | QDir::NoSymLinks);
    for (const QFileInfo& entry : entries) {
        if (entry.lastModified().toUTC() <= cutoff) {
            QFile::remove(entry.absoluteFilePath());
        }
    }
}
} // namespace

namespace {
// Shared body of saveToFilesystem()/saveToFilesystemBytes().
bool saveToFilesystemImpl(const QPixmap& capture,
                          const QByteArray& preEncodedBytes,
                          const QString& path,
                          const QString& messagePrefix)
{
    ConfigHandler config;
    const QString configuredExtension = config.saveAsFileExtension();
    QString completePath =
      FileNameHandler().properScreenshotPath(path, configuredExtension);
    if (completePath.isEmpty()) {
        // invalid filename pattern, already reported
        return false;
    }
    // Only a directory gets its file name, and subdirectories, from the pattern
    if (QFileInfo(path).isDir() && !createParentDirectories(completePath)) {
        return false;
    }
    sweepStaleScreenshotTemps(QFileInfo(completePath).absolutePath());

    // Audit (D2): the existence check in properScreenshotPath() above
    // raced the actual save - two captures in the same pattern-second
    // computed the same name and the second QSaveFile commit silently
    // replaced the first. saveCaptureAtomically() now re-probes the
    // final path with an exclusive create immediately before commit and
    // auto-numerates on EEXIST, shrinking the window to probe->commit.
    QString errorString;
    QString resolvedPath;
    const bool okay =
      saveCaptureAtomically(capture,
                            completePath,
                            config.jpegQuality(),
                            errorString,
                            &resolvedPath,
                            /*allowRenumber=*/true,
                            preEncodedBytes,
                            configuredExtension.toLower().toLatin1());
    if (okay && !resolvedPath.isEmpty()) {
        completePath = resolvedPath;
    }

    QString saveMessage = messagePrefix;
    if (!saveMessage.isEmpty()) {
        saveMessage += " ";
    }

    if (okay) {
        saveMessage += QObject::tr("Capture saved as ") + completePath;
        AbstractLogger::info().attachNotificationPath(completePath)
          << saveMessage;
    } else {
        saveMessage += QObject::tr("Error trying to save as ") + completePath;
        if (!errorString.isEmpty()) {
            saveMessage += ": " + errorString;
        }
        AbstractLogger::error().attachNotificationPath(QString())
          << saveMessage;
    }
    return okay;
}
} // namespace

bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix)
{
    return saveToFilesystemImpl(capture, {}, path, messagePrefix);
}

bool saveToFilesystemBytes(const QPixmap& capture,
                           const QByteArray& pngBytes,
                           const QString& path,
                           const QString& messagePrefix)
{
    return saveToFilesystemImpl(capture, pngBytes, path, messagePrefix);
}

QString ShowSaveFileDialog(const QString& title, const QString& directory)
{
    QFileDialog dialog(nullptr, title, directory);
    dialog.setAcceptMode(QFileDialog::AcceptSave);

    // Build string list of supported image formats
    QStringList mimeTypeList;
    for (const auto& mimeType : QImageWriter::supportedMimeTypes()) {
        // image/heif has several aliases and they cause glitch in save dialog
        // It is necessary to keep the image/heif (otherwise HEIF plug-in from
        // kimageformats will not work) but the aliases could be filtered out.
        if (mimeType != "image/heic" && mimeType != "image/heic-sequence" &&
            mimeType != "image/heif-sequence") {
            mimeTypeList.append(mimeType);
        }
    }
    dialog.setMimeTypeFilters(mimeTypeList);

    QString suffix = ConfigHandler::getInstance()->saveAsFileExtension();
    if (suffix.isEmpty()) {
        suffix = "png";
    }
    QString defaultMimeType =
      QMimeDatabase().mimeTypeForFile("image." + suffix).name();
    dialog.selectMimeTypeFilter(defaultMimeType);
    dialog.setDefaultSuffix(suffix);
    // Follow the format picked in the file type dropdown: use its suffix
    // when the typed name has none, and swap the extension of a name that
    // already has one (the Qt dialog does this itself, GTK's does not).
    QObject::connect(&dialog,
                     &QFileDialog::filterSelected,
                     &dialog,
                     [&dialog](const QString&) {
                         QString newSuffix =
                           QMimeDatabase()
                             .mimeTypeForName(dialog.selectedMimeTypeFilter())
                             .preferredSuffix();
                         if (newSuffix.isEmpty()) {
                             return;
                         }
                         dialog.setDefaultSuffix(newSuffix);
                         QStringList files = dialog.selectedFiles();
                         if (files.isEmpty()) {
                             return;
                         }
                         QFileInfo info(files.constFirst());
                         QString oldSuffix = info.suffix().toLower();
                         if (oldSuffix != newSuffix &&
                             QImageWriter::supportedImageFormats().contains(
                               oldSuffix.toLatin1())) {
                             dialog.selectFile(info.dir().filePath(
                               info.completeBaseName() + "." + newSuffix));
                         }
                     });
    if (dialog.exec() == QDialog::Accepted) {
        const QStringList files = dialog.selectedFiles();
        // Some dialog backends report Accepted with no selection.
        if (files.isEmpty()) {
            return {};
        }
        return files.constFirst();
    } else {
        return {};
    }
}

bool saveToClipboardMime(const QPixmap& capture,
                         const QString& imageType,
                         const QByteArray& preencodedBytes)
{
    QByteArray array;
    // Audit (P2/M3): when the export already pool-encoded the bytes (raw /
    // PNG-path save / save-after-copy), the PNG clipboard paths used to
    // re-encode synchronously on the GUI thread at completion. Reuse the
    // bytes when the requested type matches them (png, or jpeg when the
    // pool encoded JPEG for a JPEG clipboard); a mismatched request still
    // encodes (the pre-encoded bytes are the other format).
    const bool reuseBytes =
      (imageType == "png" || imageType == "jpeg") &&
      !preencodedBytes.isEmpty() &&
      ((imageType == "png" && preencodedBytes.startsWith("\x89PNG")) ||
       (imageType == "jpeg" && preencodedBytes.startsWith("\xFF\xD8\xFF")));
    if (reuseBytes) {
        array = preencodedBytes;
    } else {
        QBuffer buffer{ &array };
        // Audit: capture.save() encodes without a separate full-screen
        // toImage() copy (as exportCapture's raw path already did). Open
        // the buffer first so QPixmap::save writes into it directly.
        if (!buffer.open(QIODevice::WriteOnly) ||
            !capture.save(&buffer,
                          imageType.toUpper().toLatin1().constData(),
                          imageType == "jpeg"
                            ? ConfigHandler::getInstance()->jpegQuality()
                            : -1)) {
            // saveToClipboard() logs the failure; keep one log site (D6).
            return false;
        }
    }

    auto* mimeData = new QMimeData();

#if defined(Q_OS_MACOS)
    // Publish the encoded bytes first (as public.png / public.jpeg) so
    // apps pick them over TIFF, then setImageData for a public.tiff
    // fallback that macOS can always access.
    ensureEncodedImageUtiConverter();
    mimeData->setData("image/" + imageType, array);
    mimeData->setImageData(
      QImage::fromData(array, imageType.toUpper().toUtf8().constData()));
    QApplication::clipboard()->setMimeData(mimeData);
#elif defined(USE_WAYLAND_CLIPBOARD)
    if (QGuiApplication::platformName() == "wayland") {
        mimeData->setImageData(
          QImage::fromData(array, imageType.toUpper().toUtf8().constData()));
        mimeData->setData(QStringLiteral("x-kde-force-image-copy"),
                          QByteArray());
        KSystemClipboard::instance()->setMimeData(mimeData,
                                                  QClipboard::Clipboard);
    } else {
        mimeData->setData("image/" + imageType, array);
        QApplication::clipboard()->setMimeData(mimeData);
    }
#else
    mimeData->setData("image/" + imageType, array);
    QApplication::clipboard()->setMimeData(mimeData);
#endif
    // Audit D3: setMimeData has no failure return either, so verify the
    // clipboard actually holds image data. Without this a locked clipboard
    // turned the mime fallback (and the JPEG/Wayland/macOS paths) into the
    // same false success the setPixmap verification was added to prevent.
    // Audit (perf): verify by presence + non-trivial size instead of a
    // decode round-trip -- decoding a multi-MP PNG back just to check it
    // costs tens to hundreds of ms on the capture-completion path. A
    // locked/failed clipboard holds no data (or only trivial data), and
    // we just encoded `array` ourselves, so an empty/small read-back is a
    // reliable failure signal. (hasImage() is still unFAILable here: the
    // offscreen platform and lazy providers report false while holding
    // valid image/png data -- hence the format+size check.)
    // Perf (audit 7): the encoded array is already materialized (we
    // encoded it), so data(mime) reads the local provider's bytes, not
    // a fresh encode. Keep the size check here -- it costs nothing --
    // but the setPixmap path above no longer forces an encode.
    // Prefer the image variant where offered: it proves a real image
    // transferred without forcing data(mime) to materialize (which on
    // real platforms eagerly serializes / PNG-encodes the whole capture
    // on every copy, M6). Raw-bytes-only providers offer no variant, so
    // the byte-size proof stands there -- we encoded `array` ourselves
    // just above, so an empty/small read-back is the reliable failure
    // signal. (hasFormat() alone is NOT proof: a lazy provider can list
    // a format whose rendering then fails and returns no bytes.)
    // Audit: success must prove OUR capture landed, not merely that the
    // clipboard holds some image. If setMimeData silently failed
    // (clipboard locked by another app) the previous clipboard image
    // would satisfy a bare presence check and report a false success.
    // A dimension match against the capture we just handed over is the
    // available identity proof on both the image-variant and the
    // raw-bytes paths. On the raw-bytes path the bytes are already ours
    // (just encoded above), so dimensions come from the image header
    // via QImageReader -- no full decode on the completion path.
    const auto holdsEncodedImage = [&capture](const QMimeData* held,
                                              const QString& mime) {
        if (held == nullptr || !held->hasFormat(mime)) {
            return false;
        }
        const QVariant image = held->imageData();
        if (!image.isNull()) {
            const QImage img = qvariant_cast<QImage>(image);
            return !img.isNull() && img.size() == capture.size();
        }
        const QByteArray bytes = held->data(mime);
        if (bytes.size() <= static_cast<int>(mime.size()) + 64) {
            return false;
        }
        // Header-only read: size() needs no pixel decode, so this stays
        // cheap on the completion path. NOTE: QImageReader(QByteArray)
        // would treat the bytes as a filename; the device overload is
        // required.
        QBuffer buffer(const_cast<QByteArray*>(&bytes));
        if (!buffer.open(QIODevice::ReadOnly)) {
            return false;
        }
        QImageReader reader(&buffer);
        return reader.canRead() && reader.size() == capture.size();
    };
#if defined(USE_WAYLAND_CLIPBOARD)
    if (QGuiApplication::platformName() == "wayland") {
        const QMimeData* held =
          KSystemClipboard::instance()->mimeData(QClipboard::Clipboard);
        const QString mime = QStringLiteral("image/") + imageType;
        // Audit: the old hasImage() fallback defeated the dimension
        // proof -- a stale clipboard image of another size would report
        // success. holdsEncodedImage already covers the
        // setImageData-only path via its image-variant dimension check.
        return holdsEncodedImage(held, mime);
    }
#endif
    const QMimeData* held = QApplication::clipboard()->mimeData();
    const QString mime = QStringLiteral("image/") + imageType;
    return holdsEncodedImage(held, mime);
}

bool writeCaptureToClipboard(const QPixmap& capture,
                             const QByteArray& preencodedPngBytes)
{
    // Qt exposes no failure return for setPixmap; the detectable failure
    // (null pixmap, which exportCapture could pass) is guarded here, while
    // a real clipboard rejection is at least visible in the log. Report
    // success only after the write has been attempted, never before it.
    // Write only -- no notification, no save-after-copy file (see the
    // header comment): the daemon receiver uses this so the sender's
    // local side effects are not duplicated.
    // Audit: read the clipboard-format preference once through the
    // singleton instead of fresh temporaries on this completion path.
    const bool useJpg = ConfigHandler::getInstance()->useJpgForClipboard();
#if defined(Q_OS_MACOS)
    // On macOS, setPixmap uses lazy clipboard which fails when the
    // process exits ("Cannot keep promise"). Always use serialized bytes.
    const bool copied =
      saveToClipboardMime(capture, useJpg ? "jpeg" : "png", preencodedPngBytes);
#else
    bool copied = false;
    if (useJpg) {
        copied = saveToClipboardMime(capture, "jpeg", preencodedPngBytes);
    }
#if defined(Q_OS_UNIX)
    else if (DesktopInfo().waylandDetected()) {
        copied = saveToClipboardMime(capture, "png", preencodedPngBytes);
    }
#endif
    else if (capture.isNull()) {
        AbstractLogger::error()
          << QObject::tr("Error while saving to clipboard");
        return false;
    } else {
        QApplication::clipboard()->setPixmap(capture);
        // Audit: setPixmap has no failure return, so verify the clipboard
        // actually holds an image and retry once via serialized bytes.
        // Without this a locked/hung clipboard owner turned a failed copy
        // into a false captureTaken success. Presence + non-trivial size
        // (see saveToClipboardMime) replaces the old decode round-trip.
        // Perf (audit 7): on Windows setPixmap is lazy (delayed
        // rendering -- no encode until a paste target asks). Reading
        // data(mime) here MATERIALIZES the encode synchronously on the
        // UI thread, defeating that lazy path on every copy-only
        // capture. Verify by format presence only (hasFormat + the
        // format list): a locked/failed clipboard holds no image
        // format at all, which is the detectable failure; the
        // false-success risk a bare hasImage() carried (only
        // application/x-qt-image offered) is still caught because the
        // serialized image/png|jpeg formats themselves must be present.
        const QMimeData* held = QApplication::clipboard()->mimeData();
        // Prefer the image variant: data(mime) here would force Qt to
        // PNG-encode the just-set pixmap (the expensive path). The
        // raw-bytes fallback keeps the byte-size proof for providers
        // that offer no image variant; hasFormat() alone is not proof
        // (a lazy provider can list a format whose rendering fails).
        // Audit: NO data(mime) fallback here. On the setPixmap path the
        // provider is lazy, so asking for bytes materializes a full PNG
        // encode on the GUI thread -- the very cost this path exists to
        // avoid -- and the failure path then encodes again inside
        // saveToClipboardMime(). Format + image-variant presence, plus a
        // dimension match against our capture, is the proof: a locked
        // clipboard whose set silently failed still holds the PREVIOUS
        // image, whose dimensions (for any realistic stale copy) differ
        // from ours; a stale image of coincidentally-equal dimensions is
        // accepted only on the variant path, where the provider handed
        // back a real image without forcing an encode.
        const auto holdsSerializedImage = [held, &capture](const char* mime) {
            if (held == nullptr ||
                !held->hasFormat(QString::fromLatin1(mime))) {
                return false;
            }
            const QVariant image = held->imageData();
            if (image.isNull()) {
                return false;
            }
            const QImage img = qvariant_cast<QImage>(image);
            return !img.isNull() && img.size() == capture.size();
        };
        const bool holdsImage = holdsSerializedImage("image/png") ||
                                holdsSerializedImage("image/jpeg");
        if (holdsImage) {
            copied = true;
        } else {
            copied = saveToClipboardMime(capture, "png", preencodedPngBytes);
        }
    }
#endif
    if (!copied) {
        AbstractLogger::error()
          << QObject::tr("Error while saving to clipboard");
        return false;
    }
    return true;
}

// If data is saved to the clipboard before the notification is sent via
// dbus, the application freezes.
bool saveToClipboard(const QPixmap& capture)
{
    return saveToClipboardBytes(capture, {});
}

bool saveToClipboardBytes(const QPixmap& capture,
                          const QByteArray& preencodedBytes)
{
    // Audit (P2/M3): thread the export's pool-encoded bytes into the
    // clipboard write too, so save-after-copy configs on the mandated
    // mime paths (macOS/Wayland/JPEG-configured) do not pay the encode
    // twice. The Windows setPixmap path stays lazy and ignores them.
    if (!writeCaptureToClipboard(capture, preencodedBytes)) {
        return false;
    }
    // If we are able to properly save the file, save the file and copy to
    // clipboard. With pre-encoded bytes the save-after-copy file reuses
    // the export's single encode instead of re-encoding the pixmap
    // (bytesMatchFormat gates the reuse to the resolved extension, so a
    // JPEG pool encode for the clipboard never lands in a PNG file).
    // Audit: one local ConfigHandler for the whole completion path
    // instead of four temporaries (each re-syncs the INI on first access).
    ConfigHandler config;
    const QString savePath = config.savePath();
    if (config.saveAfterCopy() && !savePath.isEmpty()) {
        if (!preencodedBytes.isEmpty()) {
            saveToFilesystemBytes(capture,
                                  preencodedBytes,
                                  savePath,
                                  QObject::tr("Capture saved to clipboard."));
        } else {
            saveToFilesystem(
              capture, savePath, QObject::tr("Capture saved to clipboard."));
        }
    } else {
        AbstractLogger() << QObject::tr("Capture saved to clipboard.");
    }
    return true;
}

class ClipboardWatcherMimeData : public QMimeData
{
public:
    ClipboardWatcherMimeData(const QImage& img, QWidget* owner)
      : m_image(img)
      , m_owner(owner)
    {}

protected:
    QStringList formats() const override
    {
        return { QStringLiteral("image/png"),
                 QStringLiteral("application/x-qt-image") };
    }

    QVariant retrieveData(const QString& mimeType,
                          QMetaType type) const override
    {
        if (mimeType == QLatin1String("application/x-qt-image")) {
            notifyOwner(true);
            return QVariant::fromValue(m_image);
        }
        if (mimeType == QLatin1String("image/png")) {
            QByteArray ba;
            QBuffer buffer(&ba);
            const bool encodedOk =
              buffer.open(QIODevice::WriteOnly) && m_image.save(&buffer, "PNG");
            notifyOwner(encodedOk);
            return ba;
        }
        auto result = QMimeData::retrieveData(mimeType, type);
        if (result.isValid())
            notifyOwner(true);
        return result;
    }

private:
    void notifyOwner(bool encodedOk) const
    {
        if (m_notified || m_owner.isNull())
            return;
        m_notified = true;
        // Audit (R1/D2): a failed lazy encode must not claim success. The
        // image/png retrieval only reaches here after the save attempt;
        // report the failure instead of the usual success line, and mark
        // the owner so its destructor emits captureFailed rather than
        // closing silently into the success path.
        if (encodedOk) {
            AbstractLogger::info()
              << QObject::tr("Capture saved to clipboard.");
        } else {
            AbstractLogger::error()
              << QObject::tr("Error while saving to clipboard");
            if (auto* captureWidget = qobject_cast<CaptureWidget*>(m_owner)) {
                captureWidget->markClipboardWorkaroundFailed();
            }
        }
        QPointer<QWidget> guard = m_owner;
        QTimer::singleShot(0, [guard]() {
            if (guard)
                guard->close();
        });
    }

    QImage m_image;
    mutable bool m_notified{ false };
    QPointer<QWidget> m_owner;
};

bool saveToClipboardGnomeWorkaround(const QPixmap& pixmap, QWidget* keepAlive)
{
    // Audit (R1): a null pixmap encodes to nothing; the old code handed
    // the compositor an empty image and reported success
    // unconditionally. Report the failure the export path already
    // treats as captureFailed.
    if (pixmap.isNull()) {
        AbstractLogger::error()
          << QObject::tr("Error while saving to clipboard");
        return false;
    }
    auto* mimeData = new ClipboardWatcherMimeData(pixmap.toImage(), keepAlive);
    QClipboard* clipboard = QGuiApplication::clipboard();
    clipboard->setMimeData(mimeData);

    keepAlive->hide();

    // Safety net: force close after 500ms if compositor never fetches
    QTimer::singleShot(500, keepAlive, [keepAlive]() {
        qWarning() << "GNOME workaround timed out, compositor did not request "
                      "clipboard data within 500ms. Force closing.";
        if (keepAlive)
            keepAlive->close();
    });

    return true;
}

bool saveToFilesystemGUI(const QPixmap& capture)
{
    return saveToFilesystemGUI(capture, ShowSaveFileDialog);
}

bool saveToFilesystemGUI(
  const QPixmap& capture,
  const std::function<QString(const QString& title, const QString& path)>&
    promptSavePath)
{
    return saveToFilesystemGUIBytes(capture, {}, promptSavePath);
}

bool saveToFilesystemGUIBytes(
  const QPixmap& capture,
  const QByteArray& pngBytes,
  const std::function<QString(const QString& title, const QString& path)>&
    promptSavePath)
{
    bool okay = false;
    ConfigHandler config;
    const QString configuredExtension = config.saveAsFileExtension();
    QString defaultSavePath = config.savePath();
    if (defaultSavePath.isEmpty() || !QDir(defaultSavePath).exists() ||
        !QFileInfo(defaultSavePath).isWritable()) {
        defaultSavePath =
          QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    }
    QString savePath = FileNameHandler().properScreenshotPath(
      defaultSavePath, configuredExtension);
    if (savePath.isEmpty()) {
        // invalid filename pattern, already reported
        return okay;
    }
    const QString patternDir = QFileInfo(savePath).absolutePath();
#if defined(Q_OS_MACOS)
    for (QWidget* widget : qApp->topLevelWidgets()) {
        QString className(widget->metaObject()->className());
        if (0 ==
            className.compare(CaptureWidget::staticMetaObject.className())) {
            widget->showNormal();
            widget->hide();
            break;
        }
    }
#endif
    if (!config.savePathFixed()) {
        // The dialog cannot open inside subdirectories from the pattern that
        // do not exist yet, so it starts in the save directory rather than
        // creating them before the user accepts
        if (!QDir(patternDir).exists()) {
            savePath = FileNameHandler().properScreenshotPath(
              QDir(defaultSavePath).filePath(QFileInfo(savePath).fileName()),
              configuredExtension);
        }
        savePath = promptSavePath(QObject::tr("Save screenshot"), savePath);
    } else if (!createParentDirectories(savePath)) {
        return okay;
    }
    if (savePath == "") {
        return okay;
    }

    // Audit D8: the dialog path shares saveCaptureAtomically's temp
    // machinery, so sweep its directory too (not just auto-save's).
    sweepStaleScreenshotTemps(QFileInfo(savePath).absolutePath());

    QString errorString;
    QString resolvedPath;
    // Audit D11/D13: the dialog-confirmed path is written as confirmed
    // (overwrite included) - no renumbering, and the resolved path is
    // adopted so report/remember/clipboard name the file actually written.
    // The fixed-path branch never prompts, so it keeps renumber-on-
    // collision (its path is pattern-generated, not user-confirmed).
    okay = saveCaptureAtomically(capture,
                                 savePath,
                                 config.jpegQuality(),
                                 errorString,
                                 &resolvedPath,
                                 /*allowRenumber=*/config.savePathFixed(),
                                 pngBytes,
                                 configuredExtension.toLower().toLatin1());
    if (okay && !resolvedPath.isEmpty()) {
        savePath = resolvedPath;
    }

    if (okay) {
        // Don't use QDir::separator() here, as Qt internally always uses '/'
        QString pathNoFile = savePath.left(savePath.lastIndexOf('/'));
        // Keep the base directory when saved in the subdirectories from
        // the pattern, otherwise they would be nested again on each save
        if (QFileInfo(defaultSavePath).isDir() &&
            QDir(patternDir) != QDir(defaultSavePath) &&
            QDir(pathNoFile) == QDir(patternDir)) {
            pathNoFile = defaultSavePath;
        }

        config.setSavePath(pathNoFile);

        QString msg = QObject::tr("Capture saved as ") + savePath;
        AbstractLogger().attachNotificationPath(savePath) << msg;

        if (config.copyPathAfterSave()) {
#ifdef Q_OS_WIN
            savePath.replace('/', '\\');
#endif
            FlameshotDaemon::copyToClipboard(
              savePath, QObject::tr("Path copied to clipboard as ") + savePath);
        }
    } else {
        QString msg = QObject::tr("Error trying to save as ") + savePath;
        if (!errorString.isEmpty()) {
            msg += ": " + errorString;
        }
        AbstractLogger::error() << msg;

        QMessageBox saveErrBox(
          QMessageBox::Warning, QObject::tr("Save Error"), msg);
        saveErrBox.setWindowIcon(QIcon(GlobalValues::iconPath()));
        saveErrBox.exec();
    }

    return okay;
}
