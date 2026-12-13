// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "winlnkfileparse.h"
#include <QCache>
#include <QDir>
#include <QDirIterator>
#include <QFileIconProvider>
#include <QImageWriter>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QThread>
#include <QTimer>

// Windows-only (this TU is only built on WIN32): guard the include so the
// Linux clang-tidy compile database can parse the file -- the CI lint step
// runs clang-tidy over changed .cpp files on Ubuntu, where <shlobj.h>
// does not exist (same rationale as the windows-cli/windowshdrcapture
// exclusions, but keep the file in the lint set instead).
#if defined(Q_OS_WIN)
#include <shlobj.h>
#endif

WinLnkFileParser::WinLnkFileParser(QObject* parent)
  : QObject(parent)
{
    // Audit D9: do NOT sweep the OpenWithList registry here -- this
    // constructor runs on the GUI thread (the parser is a member of
    // AppLauncherWidget) on every Open-With open, even cache hits. The
    // graphic-app list is populated lazily by
    // ensureGraphicAppsLoaded() on first synchronous use (parseLnkFile);
    // the async path categorizes in the worker (runScan) instead.
}

void WinLnkFileParser::ensureGraphicAppsLoaded() const
{
    if (m_graphicAppsLoaded) {
        return;
    }
    m_graphicAppsLoaded = true;
    QStringList sListImgFileExt;
    for (const auto& ext : QImageWriter::supportedImageFormats()) {
        sListImgFileExt.append(ext);
    }
    const_cast<WinLnkFileParser*>(this)->getImageFileExtAssociates(
      sListImgFileExt);
}

WinLnkFileParser::~WinLnkFileParser()
{
    // Audit D2/D12: the parser owns the thread and worker for their whole
    // lifetime. Nothing self-deletes on finished (the old
    // finished -> deleteLater left m_scanThread dangling: every
    // close-after-scan dereferenced freed memory, and a rescan was
    // permanently blocked).
    //
    // Audit: on destruction mid-scan (closing Open With) the scan is
    // cancelled cooperatively via the worker's atomic flag; runScan()
    // checks it between .lnk entries and unwinds almost immediately.
    // The worker/thread pair is handed to a finished handler that frees
    // it once the thread actually exits -- nothing is leaked and the UI
    // never waits unbounded. The scan result is discarded (the receiver
    // is this dying parser, already disconnected).
    if (m_scanThread != nullptr) {
        QThread* thread = m_scanThread;
        WinLnkScanWorker* worker = m_scanWorker;
        // Disconnect the parser-facing handlers so neither the finished
        // lambda nor scanFinished can touch this dying object.
        disconnect(thread, &QThread::finished, this, nullptr);
        disconnect(worker, &WinLnkScanWorker::scanFinished, this, nullptr);
        // Cancel first (atomic store, safe cross-thread), then quit.
        if (worker != nullptr) {
            worker->requestCancel();
        }
        thread->quit();
        // Do not block the GUI thread waiting for the unwind: the detach
        // path below already frees the pair from a finished handler held
        // only by the thread itself, and the scan is cooperatively
        // cancelled above so it exits near-immediately. A short wait(0)
        // still catches the already-done case for prompt cleanup.
        if (thread->wait(0)) {
            // Finished promptly: still on the GUI thread, safe to free.
            delete worker;
            delete thread;
        } else {
            // Still unwinding: detach and free the pair from a finished
            // handler held only by the thread itself. `thread` is the
            // receiver; once finished fires, the slot deletes both.
            thread->setParent(nullptr);
            connect(thread, &QThread::finished, thread, [thread, worker]() {
                delete worker;
                delete thread;
            });
        }
        m_scanWorker = nullptr;
        m_scanThread = nullptr;
    }
}

void WinLnkFileParser::startScanAsync()
{
    if (m_scanThread != nullptr) {
        return;
    }
    m_scanWorker = new WinLnkScanWorker();
    m_scanThread = new QThread(this);
    m_scanWorker->moveToThread(m_scanThread);
    // The worker lives on the worker thread, so started() invokes
    // runScan() there directly (audit D2). On completion the worker
    // quits its thread; the parser keeps ownership (no self-delete --
    // audit D12) and nulls the members in onScanThreadFinished so a
    // later startScanAsync() can run a fresh scan.
    //
    // Audit: the worker is constructed on the GUI thread (its QObject
    // parent is the parser's thread); move the registry read out of the
    // constructor into runScan(), which already runs on the worker thread.
    connect(m_scanThread,
            &QThread::started,
            m_scanWorker,
            &WinLnkScanWorker::runScan);
    connect(m_scanWorker,
            &WinLnkScanWorker::scanFinished,
            this,
            &WinLnkFileParser::handleScanFinished);
    connect(m_scanWorker,
            &WinLnkScanWorker::scanFinished,
            m_scanThread,
            &QThread::quit);
    connect(m_scanThread, &QThread::finished, this, [this]() {
        delete m_scanWorker;
        delete m_scanThread;
        m_scanWorker = nullptr;
        m_scanThread = nullptr;
    });
    m_scanThread->start();
}

namespace {
// Shell icons are cached by exe path: the same target reached through
// several Start Menu folders (or a repeat scan) must not pay repeated
// extraction on the GUI thread.
QIcon iconForExecutable(const QString& execPath)
{
    static QCache<QString, QIcon> iconCache(256);
    if (auto* cached = iconCache.object(execPath)) {
        return *cached;
    }
    static QFileIconProvider provider;
    QIcon icon = provider.icon(QFileInfo(execPath));
    iconCache.insert(execPath, new QIcon(icon));
    return icon;
}
} // namespace

void WinLnkFileParser::handleScanFinished(
  const QVector<slickshot::openwith::ScannedApp>& apps)
{
    // Runs on the GUI thread (this parser is GUI-owned and the signal is
    // queued). Shell-icon extraction happens here: QIcon creation is
    // GUI-thread work (audit D2). Icons come from the path-keyed cache so
    // repeats across folders/scans cost a hash lookup, not an extraction.
    //
    // Audit: populate m_appList with empty icons immediately and fill the
    // real icons progressively (fillNextIconBatch, 25 per event-loop
    // turn). Extracting hundreds of shell icons in one pass froze the
    // Open With dialog just after it appeared -- the very stall the
    // async scan was added to avoid. QPointer guards the queued batches
    // against parser destruction mid-fill.
    //
    // The scanFinished emission is deferred until the fill completes:
    // the caller copies getAppsByCategory() into its app map (and the
    // process cache) on scanFinished, so emitting after the first batch
    // would snapshot blank-icon entries past batch one with no later
    // refresh. The pending result is emitted by the final batch turn.
    m_appList.clear();
    m_appList.reserve(apps.size());
    for (const auto& scanned : apps) {
        DesktopAppData app;
        app.name = scanned.name;
        app.exec = scanned.exec;
        app.categories = scanned.categories;
        m_appList.append(app);
    }
    m_pendingScanResult = apps;
    m_iconFillIndex = 0;
    fillNextIconBatch();
}

void WinLnkFileParser::fillNextIconBatch()
{
    constexpr int kIconsPerBatch = 25;
    const int end = qMin(m_iconFillIndex + kIconsPerBatch, m_appList.size());
    for (; m_iconFillIndex < end; ++m_iconFillIndex) {
        m_appList[m_iconFillIndex].icon =
          iconForExecutable(m_appList[m_iconFillIndex].exec);
    }
    if (m_iconFillIndex < m_appList.size()) {
        QPointer<WinLnkFileParser> guard(this);
        QTimer::singleShot(0, [guard]() {
            if (guard != nullptr) {
                guard->fillNextIconBatch();
            }
        });
        return;
    }
    // Fill complete (also the empty-list case): now emit the deferred
    // scanFinished so callers snapshot only fully-iconed entries.
    const QVector<slickshot::openwith::ScannedApp> result =
      std::move(m_pendingScanResult);
    m_pendingScanResult.clear();
    emit scanFinished(result);
}

WinLnkScanWorker::WinLnkScanWorker(QObject* parent)
  : QObject(parent)
{
    // Deliberately empty: the registry enumeration used to run here --
    // i.e. on the GUI thread, before the async benefit started. It now
    // runs in loadGraphicAssociates() at the top of runScan(), on the
    // worker thread.
}

void WinLnkScanWorker::loadGraphicAssociates()
{
    if (!m_GraphicAppsList.isEmpty()) {
        return;
    }
    // Graphic-app associates, read on the worker thread: per-extension
    // OpenWithList registry keys.
    QStringList sListImgFileExt;
    for (const auto& ext : QImageWriter::supportedImageFormats()) {
        sListImgFileExt.append(ext);
    }
    const QString sReg("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\"
                       "CurrentVersion\\Explorer\\FileExts\\.%1\\OpenWithList");
    for (const auto& sExt : std::as_const(sListImgFileExt)) {
        QSettings registry(sReg.arg(sExt), QSettings::NativeFormat);
        for (const auto& key : registry.allKeys()) {
            if (1 == key.size()) {
                const QString sVal = registry.value(key, QString()).toString();
                if (sVal.endsWith(QLatin1String(".exe")) &&
                    !m_GraphicAppsList.contains(sVal)) {
                    m_GraphicAppsList << sVal;
                }
            }
        }
    }
}

void WinLnkScanWorker::runScan()
{
    loadGraphicAssociates();
    // Walk only: resolve .lnk targets, dedupe, categorize. No icons here.
    QStringList sListMenuFilter;
    sListMenuFilter << "Accessibility"
                    << "Administrative Tools"
                    << "Setup"
                    << "System Tools"
                    << "Uninstall"
                    << "Update"
                    << "Updater"
                    << "Windows PowerShell";
    const QString sMenuFilter("\\b(" + sListMenuFilter.join('|') + ")\\b");
    static const QRegularExpression regexfilter(sMenuFilter);

    QVector<slickshot::openwith::ScannedApp> apps;
    auto cancelled = [this]() {
        return m_cancelled.load(std::memory_order_relaxed);
    };
    auto processDir = [&](const QDir& dir) {
        QDirIterator it(dir.absolutePath(),
                        { QStringLiteral("*.lnk") },
                        QDir::NoFilter,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            // Audit: cooperative cancellation -- the parser may be
            // destroyed mid-walk (Open With closed); unwind promptly.
            if (cancelled()) {
                return;
            }
            const QFileInfo fiLnk(it.next());
            if (regexfilter.match(fiLnk.absoluteFilePath()).hasMatch()) {
                continue;
            }
            const QFileInfo fiSymlink(fiLnk.symLinkTarget());
            if (!fiSymlink.exists() ||
                !fiSymlink.fileName().endsWith(QLatin1String(".exe")) ||
                fiSymlink.baseName().contains(QLatin1String("unins"))) {
                continue;
            }
            slickshot::openwith::ScannedApp scanned;
            scanned.name = fiLnk.baseName();
            scanned.exec = fiSymlink.absoluteFilePath();
            if (scanned.exec.isEmpty() || scanned.name.isEmpty()) {
                continue;
            }
            bool duplicate = false;
            for (const auto& existing : apps) {
                if (existing.exec == scanned.exec) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                continue;
            }
            scanned.categories =
              m_GraphicAppsList.contains(fiSymlink.fileName())
                ? QStringList{ QStringLiteral("Graphics") }
                : QStringList{ QStringLiteral("Utility") };
            apps.append(scanned);
        }
    };

    const QStringList locations =
      QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString& location : locations) {
        if (cancelled()) {
            break;
        }
        processDir(QDir(location));
    }
    const QString dir(WinLnkFileParser::getAllUsersStartMenuPath());
    if (!dir.isEmpty() && !cancelled()) {
        processDir(QDir(dir));
    }
    // Cancelled scans emit nothing: the result would be discarded by a
    // dead (parser) or absent receiver anyway.
    if (!cancelled()) {
        emit scanFinished(apps);
    }
}

DesktopAppData WinLnkFileParser::parseLnkFile(const QFileInfo& fiLnk,
                                              bool& ok) const
{
    DesktopAppData res;
    ok = true;

    QFileInfo fiSymlink(fiLnk.symLinkTarget());
    if (!fiSymlink.exists() || !fiSymlink.fileName().endsWith(".exe") ||
        fiSymlink.baseName().contains("unins")) {
        ok = false;
        return res;
    }

    res.name = fiLnk.baseName();
    res.exec = fiSymlink.absoluteFilePath();

    // Audit P2: duplicate check BEFORE icon extraction. The old order
    // paid a shell icon query for every .lnk, including duplicates that
    // were then discarded.
    for (const auto& app : m_appList) {
        if (app.exec == res.exec) {
            ok = false;
            return res;
        }
    }

    // Cache icons by exe path (shared with handleScanFinished): the same
    // target reached through several Start Menu folders must not pay
    // repeated shell extraction.
    res.icon = iconForExecutable(res.exec);

    ensureGraphicAppsLoaded();
    if (m_GraphicAppsList.contains(fiSymlink.fileName())) {
        res.categories = QStringList() << "Graphics";
    } else {
        res.categories = QStringList() << "Utility";
    }

    if (res.exec.isEmpty() || res.name.isEmpty()) {
        ok = false;
    }
    return res;
}

int WinLnkFileParser::processDirectory(const QDir& dir)
{
    QStringList sListMenuFilter;
    sListMenuFilter << "Accessibility"
                    << "Administrative Tools"
                    << "Setup"
                    << "System Tools"
                    << "Uninstall"
                    << "Update"
                    << "Updater"
                    << "Windows PowerShell";
    const QString sMenuFilter("\\b(" + sListMenuFilter.join('|') + ")\\b");
    static const QRegularExpression regexfilter(sMenuFilter);

    bool ok;
    int length = m_appList.length();
    // Go through all subfolders and *.lnk files
    QDirIterator it(dir.absolutePath(),
                    { "*.lnk" },
                    QDir::NoFilter,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFileInfo fiLnk(it.next());
        if (!regexfilter.match(fiLnk.absoluteFilePath()).hasMatch()) {
            DesktopAppData app = parseLnkFile(fiLnk, ok);
            if (ok) {
                m_appList.append(app);
            }
        }
    }

    return m_appList.length() - length;
}

QVector<DesktopAppData> WinLnkFileParser::getAppsByCategory(
  const QString& category)
{
    QVector<DesktopAppData> res;
    for (const DesktopAppData& app : std::as_const(m_appList)) {
        if (app.categories.contains(category)) {
            res.append(app);
        }
    }

    std::sort(res.begin(), res.end(), CompareAppByName());

    return res;
}

QMap<QString, QVector<DesktopAppData>> WinLnkFileParser::getAppsByCategory(
  const QStringList& categories)
{
    QMap<QString, QVector<DesktopAppData>> res;

    QVector<DesktopAppData> tmpAppList;
    for (const QString& category : categories) {
        tmpAppList = getAppsByCategory(category);
        for (const DesktopAppData& app : std::as_const(tmpAppList)) {
            res[category].append(app);
        }
    }

    return res;
}

QString WinLnkFileParser::getAllUsersStartMenuPath()
{
    QString sRet("");
#if defined(Q_OS_WIN)
    WCHAR path[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(NULL, CSIDL_COMMON_PROGRAMS, NULL, 0, path);

    if (SUCCEEDED(hr)) {
        sRet = QDir(QString::fromWCharArray(path)).absolutePath();
    }
#endif
    return sRet;
}

void WinLnkFileParser::getImageFileExtAssociates(const QStringList& sListImgExt)
{
    const QString sReg("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\"
                       "CurrentVersion\\Explorer\\FileExts\\.%1\\OpenWithList");

    for (const auto& sExt : std::as_const(sListImgExt)) {
        QString sPath(sReg.arg(sExt));
        QSettings registry(sPath, QSettings::NativeFormat);
        for (const auto& key : registry.allKeys()) {
            if (1 == key.size()) { // Keys for OpenWith apps are a, b, c, ...
                QString sVal = registry.value(key, "").toString();
                if (sVal.endsWith(".exe") &&
                    !m_GraphicAppsList.contains(sVal)) {
                    m_GraphicAppsList << sVal;
                }
            }
        }
    }
}
