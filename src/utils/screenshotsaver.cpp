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
#include <QImageWriter>
#include <QPixmap>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryFile>

#if USE_WAYLAND_CLIPBOARD
#include <KSystemClipboard>
#endif

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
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
#include "widgets/capture/capturewidget.h"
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

bool saveCaptureAtomically(const QPixmap& capture,
                           const QString& filePath,
                           int jpegQuality,
                           QString& errorString,
                           QString* resolvedPath = nullptr,
                           bool allowRenumber = true)
{
    // Audit (D2/D11): claim the final name with an exclusive create
    // immediately before writing, so two automatic captures in the same
    // pattern-second cannot both target it. On Exists, auto-numerate
    // (via a fresh exclusive probe) instead of overwriting. A real probe
    // failure (missing parent, permission) is reported as itself, never
    // as a name collision. The dialog branch passes allowRenumber=false:
    // the user explicitly confirmed that path (including overwrite), so
    // write it as confirmed instead of silently renumbering.
    QString targetPath = filePath;
    if (allowRenumber) {
        // Audit D12: loop probe->renumber a bounded number of times. ANY
        // non-Claimed second probe must fail the save - falling through to
        // QSaveFile on Exists would silently overwrite the competitor's
        // file, which is exactly the race this probe exists to close.
        QString probeError;
        bool claimed = false;
        for (int attempt = 0; attempt < 4 && !claimed; ++attempt) {
            const auto reserved =
              FileNameHandler::tryReservePath(targetPath, &probeError);
            if (reserved == FileNameHandler::ReserveResult::Claimed) {
                claimed = true;
                break;
            }
            if (reserved == FileNameHandler::ReserveResult::Failed) {
                errorString = probeError;
                return false;
            }
            // Exists: renumber and retry.
            targetPath = FileNameHandler().properScreenshotPath(targetPath);
            if (targetPath.isEmpty()) {
                errorString =
                  QObject::tr("Unable to reserve a unique filename");
                return false;
            }
        }
        if (!claimed) {
            errorString = QObject::tr("Unable to reserve a unique filename");
            return false;
        }
    }
    if (resolvedPath != nullptr) {
        *resolvedPath = targetPath;
    }
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly)) {
        errorString = file.errorString();
        return false;
    }

    const QString ext = QFileInfo(targetPath).suffix().toLower();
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
        const QByteArray configuredFmt =
          ConfigHandler().saveAsFileExtension().toLower().toLatin1();
        fmt = !configuredFmt.isEmpty() &&
                  QImageWriter::supportedImageFormats().contains(configuredFmt)
                ? configuredFmt
                : QByteArrayLiteral("png");
    }
    const char* format = fmt.constData();
    const bool encoded = (fmt == "jpg" || fmt == "jpeg")
                           ? capture.save(&file, format, jpegQuality)
                           : capture.save(&file, format);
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
} // namespace

bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix)
{
    ConfigHandler config;
    QString completePath = FileNameHandler().properScreenshotPath(
      path, config.saveAsFileExtension());
    if (completePath.isEmpty()) {
        // invalid filename pattern, already reported
        return false;
    }
    // Only a directory gets its file name, and subdirectories, from the pattern
    if (QFileInfo(path).isDir() && !createParentDirectories(completePath)) {
        return false;
    }

    // Audit (D2): the existence check in properScreenshotPath() above
    // raced the actual save - two captures in the same pattern-second
    // computed the same name and the second QSaveFile commit silently
    // replaced the first. saveCaptureAtomically() now re-probes the
    // final path with an exclusive create immediately before commit and
    // auto-numerates on EEXIST, shrinking the window to probe->commit.
    QString errorString;
    QString resolvedPath;
    const bool okay = saveCaptureAtomically(
      capture, completePath, config.jpegQuality(), errorString, &resolvedPath);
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

    QString suffix = ConfigHandler().saveAsFileExtension();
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
        return dialog.selectedFiles().constFirst();
    } else {
        return {};
    }
}

bool saveToClipboardMime(const QPixmap& capture, const QString& imageType)
{
    QByteArray array;
    QBuffer buffer{ &array };
    // Audit: capture.save() encodes without a separate full-screen
    // toImage() copy (as exportCapture's raw path already did). Open the
    // buffer first so QPixmap::save writes into it directly.
    if (!buffer.open(QIODevice::WriteOnly) ||
        !capture.save(&buffer,
                      imageType.toUpper().toLatin1().constData(),
                      imageType == "jpeg" ? ConfigHandler().jpegQuality()
                                          : -1)) {
        AbstractLogger::error()
          << QObject::tr("Error while saving to clipboard");
        return false;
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
    return true;
}

// If data is saved to the clipboard before the notification is sent via
// dbus, the application freezes.
bool saveToClipboard(const QPixmap& capture)
{
    // If we are able to properly save the file, save the file and copy to
    // clipboard.
    if ((ConfigHandler().saveAfterCopy()) &&
        (!ConfigHandler().savePath().isEmpty())) {
        saveToFilesystem(capture,
                         ConfigHandler().savePath(),
                         QObject::tr("Capture saved to clipboard."));
    } else {
        AbstractLogger() << QObject::tr("Capture saved to clipboard.");
    }
#if defined(Q_OS_MACOS)
    // On macOS, setPixmap uses lazy clipboard which fails when the
    // process exits ("Cannot keep promise"). Always use serialized bytes.
    return saveToClipboardMime(
      capture, ConfigHandler().useJpgForClipboard() ? "jpeg" : "png");
#else
    if (ConfigHandler().useJpgForClipboard()) {
        return saveToClipboardMime(capture, "jpeg");
    }
#if defined(Q_OS_UNIX)
    if (DesktopInfo().waylandDetected()) {
        return saveToClipboardMime(capture, "png");
    }
#endif
    // Qt exposes no failure return for setPixmap; the detectable failure
    // (null pixmap, which exportCapture could pass) is guarded here, while
    // a real clipboard rejection is at least visible in the log.
    if (capture.isNull()) {
        AbstractLogger::error()
          << QObject::tr("Error while saving to clipboard");
        return false;
    }
    QApplication::clipboard()->setPixmap(capture);
    return true;
#endif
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
            notifyOwner();
            return QVariant::fromValue(m_image);
        }
        if (mimeType == QLatin1String("image/png")) {
            QByteArray ba;
            QBuffer buffer(&ba);
            buffer.open(QIODevice::WriteOnly);
            m_image.save(&buffer, "PNG");
            notifyOwner();
            return ba;
        }
        auto result = QMimeData::retrieveData(mimeType, type);
        if (result.isValid())
            notifyOwner();
        return result;
    }

private:
    void notifyOwner() const
    {
        if (m_notified || m_owner.isNull())
            return;
        m_notified = true;
        AbstractLogger::info() << QObject::tr("Capture saved to clipboard.");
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
    bool okay = false;
    ConfigHandler config;
    QString defaultSavePath = ConfigHandler().savePath();
    if (defaultSavePath.isEmpty() || !QDir(defaultSavePath).exists() ||
        !QFileInfo(defaultSavePath).isWritable()) {
        defaultSavePath =
          QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    }
    QString savePath = FileNameHandler().properScreenshotPath(
      defaultSavePath, ConfigHandler().saveAsFileExtension());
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
              ConfigHandler().saveAsFileExtension());
        }
        savePath = promptSavePath(QObject::tr("Save screenshot"), savePath);
    } else if (!createParentDirectories(savePath)) {
        return okay;
    }
    if (savePath == "") {
        return okay;
    }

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
                                 /*allowRenumber=*/config.savePathFixed());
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
