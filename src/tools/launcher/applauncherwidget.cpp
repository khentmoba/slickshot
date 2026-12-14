// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "applauncherwidget.h"
#include "tools/launcher/launcheritemdelegate.h"
#include "tools/launcher/terminallauncher.h"
#include "utils/confighandler.h"
#include "utils/filenamehandler.h"
#include "utils/globalvalues.h"
#include "utils/launcherutils.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QList>
#include <QListView>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPixmap>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QTimer>
#include <QtConcurrentRun>

namespace {

#if defined(Q_OS_WIN)
QMap<QString, QString> catIconNames({ { "Graphics", "image.svg" },
                                      { "Utility", "apps.svg" } });
}
#else
QMap<QString, QString> catIconNames(
  { { "Multimedia", "applications-multimedia" },
    { "Development", "applications-development" },
    { "Graphics", "applications-graphics" },
    { "Network", "preferences-system-network" },
    { "Office", "applications-office" },
    { "Science", "applications-science" },
    { "Settings", "preferences-desktop" },
    { "System", "preferences-system" },
    { "Utility", "applications-utilities" } });
}
#endif

namespace {

constexpr int kCleanupDelayMs = 60 * 1000;
constexpr int kStaleAgeSecs = 2 * 60;

QString openWithTempDirPath()
{
    return QDir::tempPath() + QStringLiteral("/SlickShot-openwith");
}

void sweepStaleTempFiles()
{
    launcherutils::cleanupStaleOpenWithFiles(openWithTempDirPath(),
                                             kStaleAgeSecs);
}

// The Start Menu scan (hundreds of .lnk files plus image-association
// registry keys) is identical for every launch in a process. Cache the
// parsed app map after the first scan: repeat "Open With" opens reuse it
// (and skip the scan) instead of blocking the UI thread on the full scan
// again. A fresh process (the usual one-shot CLI) still scans once.
//
// Audit: the cache is TTL-bound. The long-lived daemon used to cache the
// map for the process lifetime, so newly installed apps never appeared
// until restart. Entries older than kAppMapTtlSecs are treated as stale
// and rescanned.
constexpr qint64 kAppMapTtlSecs = 5 * 60;

struct CachedAppMap
{
    QMap<QString, QVector<DesktopAppData>> map;
    bool valid = false;
    QDateTime scannedAt;
};

CachedAppMap& cachedAppMap()
{
    static CachedAppMap cache;
    return cache;
}

bool cachedAppMapFresh()
{
    const CachedAppMap& cache = cachedAppMap();
    if (!cache.valid || !cache.scannedAt.isValid()) {
        return false;
    }
    return cache.scannedAt.secsTo(QDateTime::currentDateTimeUtc()) <
           kAppMapTtlSecs;
}

#if !defined(Q_OS_WIN)
// Audit (P2): resolve theme icon names captured at parse time. Runs on
// the GUI thread when the scan lands -- never in the worker (QIcon
// construction belongs on the GUI thread) and never per file during the
// parse itself. Absolute-path icons (Icon=/usr/share/pixmaps/foo.png) are
// honoured like QIcon::fromTheme does.
void resolveDesktopIcons(QMap<QString, QVector<DesktopAppData>>& appsMap)
{
    const QIcon kDefault =
      QIcon::fromTheme(QStringLiteral("application-x-executable"));
    for (auto& appList : appsMap) {
        for (auto& app : appList) {
            if (!app.iconName.isEmpty()) {
                app.icon = QFileInfo(app.iconName).isAbsolute()
                             ? QIcon(app.iconName)
                             : QIcon::fromTheme(app.iconName, kDefault);
            } else {
                app.icon = kDefault;
            }
        }
    }
}
#endif

void markCachedAppMap(const QMap<QString, QVector<DesktopAppData>>& map)
{
    CachedAppMap& cache = cachedAppMap();
    cache.map = map;
    cache.valid = true;
    cache.scannedAt = QDateTime::currentDateTimeUtc();
}

} // namespace

AppLauncherWidget::AppLauncherWidget(const QPixmap& p, QWidget* parent)
  : QWidget(parent)
  , m_pixmap(p)
{
    setAttribute(Qt::WA_DeleteOnClose);
    QDir().mkpath(openWithTempDirPath());
    // Sweep of stale temp screenshots is a directory listing + stats over
    // every file; defer it off the open path so it cannot stall the dialog
    // (the daemon already sweeps at startup+5s as well).
    QTimer::singleShot(0, this, []() { sweepStaleTempFiles(); });
    setWindowIcon(QIcon(GlobalValues::iconPath()));
    setWindowTitle(tr("Open With"));

    m_keepOpen = ConfigHandler().keepOpenAppLauncher();

    // Audit P2 (+ upstream scan-once cache): scan the Start Menu /
    // applications directories OFF the UI thread. The constructor used
    // to recursively walk every location and extract a shell icon per
    // .lnk synchronously, freezing the capture UI for seconds on click.
    // Show the (empty) window first, scan on a worker, and populate the
    // list when the scan lands; the tab widget exists from the start so
    // search/list code can run against an empty map safely meanwhile.
    // Upstream also caches the parsed map per process (CachedAppMap):
    // repeat opens reuse it and skip the scan entirely.
    m_tabWidget = new QTabWidget;
    const int tabIconSize = GlobalValues::buttonBaseSize();
    m_tabWidget->setIconSize(QSize(tabIconSize, tabIconSize));
    initListWidget();

#if defined(Q_OS_WIN)
    if (cachedAppMapFresh()) {
        m_appsMap = cachedAppMap().map;
        initAppMap();
        while (m_tabWidget->count() > 0) {
            QWidget* w = m_tabWidget->widget(0);
            m_tabWidget->removeTab(0);
            delete w;
        }
        initListWidget();
    } else {
        connect(&m_parser,
                &WinLnkFileParser::scanFinished,
                this,
                [this](const QVector<slickshot::openwith::ScannedApp>&) {
                    initAppMap();
                    markCachedAppMap(m_appsMap);
                    // Rebuild tabs if the populated map changes them (empty on
                    // first scan); simplest correct behaviour: clear and
                    // re-init.
                    while (m_tabWidget->count() > 0) {
                        QWidget* w = m_tabWidget->widget(0);
                        m_tabWidget->removeTab(0);
                        delete w;
                    }
                    initListWidget();
                    if (m_lineEdit != nullptr) {
                        searchChanged(m_lineEdit->text());
                    }
                });
        m_parser.startScanAsync();
    }
#else
    // Audit (P2): non-Windows used to scan every .desktop file
    // synchronously in this constructor (the exact freeze the Windows
    // async path was built to avoid, and worse with recursive walking).
    // Scan on a worker thread with result-mapped delivery instead; the
    // window shows empty first and search/list code tolerates an empty
    // map meanwhile. Icons resolve on the GUI thread when the results
    // land (resolveDesktopIcons below).
    if (cachedAppMapFresh()) {
        m_appsMap = cachedAppMap().map;
        initAppMap();
        while (m_tabWidget->count() > 0) {
            QWidget* w = m_tabWidget->widget(0);
            m_tabWidget->removeTab(0);
            delete w;
        }
        initListWidget();
    } else {
        const QStringList appsLocations = QStandardPaths::standardLocations(
          QStandardPaths::ApplicationsLocation);
        auto future = QtConcurrent::run([appsLocations]() {
            DesktopFileParser parser;
            for (const QString& loc : appsLocations) {
                parser.processDirectory(QDir(loc));
            }
            return parser.getAppsByCategory(
              QStringList{ QStringLiteral("AudioVideo"),
                           QStringLiteral("Audio"),
                           QStringLiteral("Video"),
                           QStringLiteral("Development"),
                           QStringLiteral("Graphics"),
                           QStringLiteral("Network"),
                           QStringLiteral("Office"),
                           QStringLiteral("Science"),
                           QStringLiteral("Settings"),
                           QStringLiteral("System"),
                           QStringLiteral("Utility") });
        });
        auto* watcher =
          new QFutureWatcher<QMap<QString, QVector<DesktopAppData>>>(this);
        connect(
          watcher,
          &QFutureWatcher<QMap<QString, QVector<DesktopAppData>>>::finished,
          this,
          [this, watcher]() {
              watcher->deleteLater();
              QMap<QString, QVector<DesktopAppData>> scanned =
                watcher->result();
              resolveDesktopIcons(scanned);
              m_parserApps = scanned;
              m_scanLanded = true;
              initAppMap();
              markCachedAppMap(m_appsMap);
              while (m_tabWidget->count() > 0) {
                  QWidget* w = m_tabWidget->widget(0);
                  m_tabWidget->removeTab(0);
                  delete w;
              }
              initListWidget();
              if (m_lineEdit != nullptr) {
                  searchChanged(m_lineEdit->text());
              }
          });
        watcher->setFuture(future);
    }
#endif

#if !defined(Q_OS_WIN)
    // The terminal candidates are Unix terminal names resolved through PATH;
    // on Windows none exist, so the checkbox only ever failed to launch.
    m_terminalCheckbox = new QCheckBox(tr("Launch in terminal"), this);
#else
    m_terminalCheckbox = new QCheckBox(tr("Launch in terminal"), this);
    m_terminalCheckbox->hide();
#endif
    m_keepOpenCheckbox = new QCheckBox(tr("Keep open after selection"), this);
    m_keepOpenCheckbox->setChecked(ConfigHandler().keepOpenAppLauncher());
    connect(m_keepOpenCheckbox,
            &QCheckBox::clicked,
            this,
            &AppLauncherWidget::checkboxClicked);

    // search items
    m_lineEdit = new QLineEdit;
    connect(m_lineEdit,
            &QLineEdit::textChanged,
            this,
            &AppLauncherWidget::searchChanged);
    m_filterList = new QListWidget;
    m_filterList->hide();
    configureListView(m_filterList);
    connect(
      m_filterList, &QListWidget::clicked, this, &AppLauncherWidget::launch);

    m_layout = new QVBoxLayout(this);
    m_layout->addWidget(m_filterList);
    m_layout->addWidget(m_tabWidget);
    m_layout->addWidget(m_lineEdit);
    m_layout->addWidget(m_keepOpenCheckbox);
    m_layout->addWidget(m_terminalCheckbox);
    m_lineEdit->setFocus();
}

AppLauncherWidget::~AppLauncherWidget()
{
    // Audit: closing the dialog without launching left the setAutoRemove
    // (false) temp PNG behind until the 120 s stale sweep. After a
    // successful launch m_tempFile is null (releaseTempFile), so this
    // only cleans the un-launched case; the delayed removal scheduled
    // on success still owns its own path.
    removeTempFile();
}

void AppLauncherWidget::scheduleTempFileRemoval(const QString& path,
                                                int delayMs)
{
    if (path.isEmpty()) {
        return;
    }
    // The external application needs time to open the file after startDetached
    // returns, so never remove it while the dialog is being destroyed.
    QTimer::singleShot(delayMs, [path]() { QFile::remove(path); });
}

void AppLauncherWidget::removeTempFile()
{
    if (!m_tempFile) {
        return;
    }
    const QString path = m_tempFile->fileName();
    delete m_tempFile;
    m_tempFile = nullptr;
    if (!path.isEmpty()) {
        QFile::remove(path);
    }
}

void AppLauncherWidget::releaseTempFile()
{
    if (!m_tempFile) {
        return;
    }
    delete m_tempFile;
    m_tempFile = nullptr;
}

void AppLauncherWidget::launch(const QModelIndex& index)
{
    if (!m_tempFile || !QFileInfo(m_tempFile->fileName()).isReadable()) {
        removeTempFile();
        // _XXXXXX is how Qt temporary files are mocked before substitution.
        // Subdirectories from the filename pattern are not used here.
        m_tempFile = new QTemporaryFile(
          openWithTempDirPath() + "/" +
            QFileInfo(FileNameHandler().parsedPattern()).fileName() +
            "_XXXXXX.png",
          this);
        m_tempFile->setAutoRemove(false);
        if (!m_tempFile->open()) {
            QMessageBox::about(
              this, tr("Error"), tr("Unable to write in") + QDir::tempPath());
            removeTempFile();
            return;
        }
        bool ok = m_pixmap.save(m_tempFile, "PNG");
        m_tempFile->close();
        if (!ok) {
            QMessageBox::about(
              this, tr("Error"), tr("Unable to write in") + QDir::tempPath());
            removeTempFile();
            return;
        }
    }
    // Heuristically, if there is a % in the command we assume it is the file
    // name slot
    QString command = index.data(Qt::UserRole).toString();
    const QString tempFilePath = m_tempFile->fileName();
#if defined(Q_OS_WIN)
    // Do not split on Windows, since file path can contain spaces
    // and % is not used in lnk files
    QStringList prog_args;
    prog_args << command;
#else
    QStringList prog_args = QProcess::splitCommand(command);
#endif
    // Expand standard .desktop file placeholders (%f/%F/%u/%U) while
    // unescaping %% and stripping metadata codes (%i/%c/%k).
    bool replaced = false;
    QStringList expandedArgs;
    expandedArgs.reserve(prog_args.size() + 1);
    for (const QString& arg : prog_args) {
        if (arg == QLatin1String("%i") || arg == QLatin1String("%c") ||
            arg == QLatin1String("%k")) {
            continue;
        }
        QString out;
        out.reserve(arg.size());
        for (int i = 0; i < arg.size(); ++i) {
            if (arg.at(i) == QLatin1Char('%') && i + 1 < arg.size()) {
                const QChar code = arg.at(i + 1);
                if (code == QLatin1Char('%')) {
                    out.append(QLatin1Char('%'));
                    ++i;
                    continue;
                }
                if (code == QLatin1Char('f') || code == QLatin1Char('F') ||
                    code == QLatin1Char('u') || code == QLatin1Char('U')) {
                    out.append(tempFilePath);
                    replaced = true;
                    ++i;
                    continue;
                }
                if (code == QLatin1Char('i') || code == QLatin1Char('c') ||
                    code == QLatin1Char('k')) {
                    ++i;
                    continue;
                }
            }
            out.append(arg.at(i));
        }
        expandedArgs.append(out);
    }
    prog_args = std::move(expandedArgs);
    if (!replaced) {
        prog_args.append(tempFilePath);
    }
    if (prog_args.isEmpty() || prog_args.at(0).trimmed().isEmpty()) {
        removeTempFile();
        return;
    }
    QString app_name = prog_args.at(0);
    bool inTerminal =
      index.data(Qt::UserRole + 1).toBool() || m_terminalCheckbox->isChecked();
    bool launched = false;
    if (inTerminal) {
        launched = TerminalLauncher::launchDetached(prog_args);
        if (!launched) {
            QMessageBox::about(
              this, tr("Error"), tr("Unable to launch in terminal."));
        }
    } else {
        const QString workingDir =
          launcherutils::safeWorkingDirectory(app_name);
        prog_args.removeAt(0); // strip program name out
        launched = QProcess::startDetached(app_name, prog_args, workingDir);
        if (!launched) {
            QMessageBox::about(
              this, tr("Error"), tr("Unable to launch application."));
        }
    }
    if (!launched) {
        removeTempFile();
        return;
    }
    scheduleTempFileRemoval(tempFilePath, kCleanupDelayMs);
    releaseTempFile();
    if (!m_keepOpen) {
        close();
    }
}

void AppLauncherWidget::checkboxClicked(const bool enabled)
{
    m_keepOpen = enabled;
    ConfigHandler().setKeepOpenAppLauncher(enabled);
    m_keepOpenCheckbox->setChecked(enabled);
}

void AppLauncherWidget::searchChanged(const QString& text)
{
    if (text.isEmpty()) {
        m_filterList->hide();
        m_tabWidget->show();
    } else {
        m_tabWidget->hide();
        m_filterList->show();
        m_filterList->clear();
        const QRegularExpression regexp(
          QRegularExpression::wildcardToRegularExpression("*" + text + "*"),
          QRegularExpression::CaseInsensitiveOption);
        QVector<DesktopAppData> apps;

        for (auto const& i : catIconNames.toStdMap()) {
            const QString& cat = i.first;
            if (!m_appsMap.contains(cat)) {
                continue;
            }
            const QVector<DesktopAppData>& appList = m_appsMap[cat];
            for (const DesktopAppData& app : appList) {
                if (!apps.contains(app) && (app.name.contains(regexp) ||
                                            app.description.contains(regexp))) {
                    apps.append(app);
                }
            }
        }
        addAppsToListWidget(m_filterList, apps);
    }
}

void AppLauncherWidget::initListWidget()
{
    for (auto const& i : catIconNames.toStdMap()) {
        const QString& cat = i.first;
        const QString& iconName = i.second;

        if (!m_appsMap.contains(cat)) {
            continue;
        }

        auto* itemsWidget = new QListWidget();
        configureListView(itemsWidget);

        const QVector<DesktopAppData>& appList = m_appsMap[cat];
        addAppsToListWidget(itemsWidget, appList);

#if defined(Q_OS_WIN)
        QColor background = this->palette().window().color();
        bool isDark = ColorUtils::colorIsDark(background);
        QString modifier =
          isDark ? PathInfo::whiteIconPath() : PathInfo::blackIconPath();
        m_tabWidget->addTab(
          itemsWidget, QIcon(modifier + iconName), QLatin1String(""));
#else
        m_tabWidget->addTab(
          itemsWidget, QIcon::fromTheme(iconName), QLatin1String(""));
#endif
        m_tabWidget->setTabToolTip(m_tabWidget->count(), cat);
        if (cat == QLatin1String("Graphics")) {
            m_tabWidget->setCurrentIndex(m_tabWidget->count() - 1);
        }
    }
}

void AppLauncherWidget::initAppMap()
{
    // Reuse the first launch's parsed map within this process (see
    // CachedAppMap): the unified form below is a pure function of the scan.
    // Audit: TTL-bound -- a stale entry falls through to a rescan instead
    // of being served forever by the long-lived daemon.
    CachedAppMap& cache = cachedAppMap();
    if (cachedAppMapFresh()) {
        m_appsMap = cache.map;
        return;
    }
    QStringList categories({ "AudioVideo",
                             "Audio",
                             "Video",
                             "Development",
                             "Graphics",
                             "Network",
                             "Office",
                             "Science",
                             "Settings",
                             "System",
                             "Utility" });

#if defined(Q_OS_WIN)
    m_appsMap = m_parser.getAppsByCategory(categories);
#else
    // Audit (P2): the Linux scan lands in m_parserApps from the worker
    // (already category-grouped with icons resolved). Before it lands
    // m_scanLanded is false and the map stays empty -- the dialog simply
    // has no apps yet, which search/list code tolerates (review D6: an
    // is-empty test conflated "not landed" with "landed empty" and the
    // old member fallback could never yield apps anyway, so it is gone).
    if (m_scanLanded) {
        m_appsMap = m_parserApps;
    }
#endif

    // Unify multimedia.
    QVector<DesktopAppData> multimediaList;
    QStringList multimediaNames;
    multimediaNames << QStringLiteral("AudioVideo") << QStringLiteral("Audio")
                    << QStringLiteral("Video");
    for (const QString& name : std::as_const(multimediaNames)) {
        if (!m_appsMap.contains(name)) {
            continue;
        }
        for (const auto& i : m_appsMap[name]) {
            if (!multimediaList.contains(i)) {
                multimediaList.append(i);
            }
        }
        m_appsMap.remove(name);
    }

    if (!multimediaList.isEmpty()) {
        m_appsMap.insert(QStringLiteral("Multimedia"), multimediaList);
    }

    markCachedAppMap(m_appsMap);
}

void AppLauncherWidget::configureListView(QListWidget* widget)
{
    widget->setItemDelegate(new LauncherItemDelegate());
    widget->setViewMode(QListWidget::IconMode);
    widget->setResizeMode(QListView::Adjust);
    widget->setSpacing(4);
    widget->setFlow(QListView::LeftToRight);
    widget->setDragEnabled(false);
    widget->setMinimumWidth(GlobalValues::buttonBaseSize() * 11);
    connect(widget, &QListWidget::clicked, this, &AppLauncherWidget::launch);
}

void AppLauncherWidget::addAppsToListWidget(
  QListWidget* widget,
  const QVector<DesktopAppData>& appList)
{
    for (const DesktopAppData& app : appList) {
        auto* buttonItem = new QListWidgetItem(widget);
        buttonItem->setData(Qt::DecorationRole, app.icon);
        buttonItem->setData(Qt::DisplayRole, app.name);
        buttonItem->setData(Qt::UserRole, app.exec);
        buttonItem->setData(Qt::UserRole + 1, app.showInTerminal);
        QColor foregroundColor =
          this->palette().color(QWidget::foregroundRole());
        buttonItem->setForeground(foregroundColor);

        buttonItem->setIcon(app.icon);
        buttonItem->setText(app.name);
        buttonItem->setToolTip(app.description);
    }
}

void AppLauncherWidget::keyPressEvent(QKeyEvent* keyEvent)
{
    if (keyEvent->key() == Qt::Key_Escape) {
        close();
    } else if (keyEvent->key() == Qt::Key_Return) {
        // Audit D2: currentWidget() is null before the async scan lands
        // (no tabs yet) -- guard instead of dereferencing it.
        auto* widget = qobject_cast<QListWidget*>(m_tabWidget->currentWidget());
        if (m_filterList->isVisible())
            widget = m_filterList;
        if (widget == nullptr) {
            return;
        }
        auto* item = widget->currentItem();
        if (item == nullptr) {
            item = widget->item(0);
            if (item != nullptr) {
                widget->setCurrentItem(item);
            }
        }
        // Empty filtered list: launching would execute the temp PNG itself.
        if (item == nullptr || !widget->currentIndex().isValid()) {
            return;
        }
        QModelIndex const idx = widget->currentIndex();
        AppLauncherWidget::launch(idx);
    } else {
        QWidget::keyPressEvent(keyEvent);
    }
}
