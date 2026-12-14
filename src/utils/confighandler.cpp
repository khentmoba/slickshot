// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "confighandler.h"
#include "tools/capturetool.h"
#include "utils/abstractlogger.h"
#include "utils/valuehandler.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QKeySequence>
#include <QMap>
#include <QSet>
#include <QSharedPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QVector>
#include <stdexcept>

#if defined(Q_OS_MACOS)
#include <QProcess>
#endif

// HELPER FUNCTIONS

#if defined(Q_OS_WIN)
namespace {

bool runEntryMatchesCurrentBinary(const QString& val)
{
    QString currentPath =
      QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString unquoted = val.trimmed();
    if (unquoted.startsWith('"') && unquoted.endsWith('"') &&
        unquoted.length() >= 2) {
        unquoted = unquoted.mid(1, unquoted.length() - 2).trimmed();
    }
    return unquoted.compare(currentPath, Qt::CaseInsensitive) == 0;
}

} // namespace
#endif

bool verifyLaunchFile()
{
#if defined(Q_OS_UNIX)
    QString path = QStandardPaths::locate(QStandardPaths::GenericConfigLocation,
                                          "autostart/",
                                          QStandardPaths::LocateDirectory) +
                   "Flameshot.desktop";
    bool res = QFile(path).exists();
#elif defined(Q_OS_WIN)
    QSettings bootUpSettings(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
      QSettings::NativeFormat);
    bool res = runEntryMatchesCurrentBinary(
      bootUpSettings.value("SlickShot").toString());
#endif
    return res;
}

#if defined(Q_OS_WIN)
bool hasLegacyRunEntry()
{
    QSettings bootUpSettings(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
      QSettings::NativeFormat);
    return runEntryMatchesCurrentBinary(
      bootUpSettings.value("Flameshot").toString());
}
#endif

// VALUE HANDLING

/**
 * Use this to declare a setting with a type that is either unrecognized by
 * QVariant or if you need to place additional constraints on its value.
 * @param KEY Name of the setting as in the config file
 *            (a C-style string literal)
 * @param TYPE An instance of a `ValueHandler` derivative. This must be
 *             specified in the form of a constructor, or the macro will
 *             misbehave.
 */
#define OPTION(KEY, TYPE)                                                      \
    {                                                                          \
        /* NOLINTNEXTLINE(bugprone-macro-parentheses) */                       \
        QStringLiteral(KEY), QSharedPointer<ValueHandler>(new TYPE)            \
    }

#define SHORTCUT(NAME, DEFAULT_VALUE)                                          \
    {                                                                          \
        QStringLiteral(NAME), QSharedPointer<KeySequence>(new KeySequence(     \
                                QKeySequence(QLatin1String(DEFAULT_VALUE))))   \
    }

/**
 * This map contains all the information that is needed to parse, verify and
 * preprocess each configuration option in the General section.
 * NOTE: Please keep it well structured
 */
// clang-format off
static QMap<class QString, QSharedPointer<ValueHandler>>
        recognizedGeneralOptions = {
//         KEY                            TYPE                 DEFAULT_VALUE
    OPTION("showHelp"                    ,Bool               ( true          )),
    OPTION("showSidePanelButton"         ,Bool               ( true          )),
    OPTION("showDesktopNotification"     ,Bool               ( true          )),
    OPTION("showAbortNotification"       ,Bool               ( true          )),
    OPTION("disabledTrayIcon"            ,Bool               ( false         )),
    OPTION("historyConfirmationToDelete" ,Bool               ( true          )),
#if !defined(DISABLE_UPDATE_CHECKER)
    OPTION("checkForUpdates"             ,Bool               ( true          )),
#endif
    OPTION("allowMultipleGuiInstances"   ,Bool               ( false         )),
    OPTION("showMagnifier"               ,Bool               ( false         )),
    OPTION("squareMagnifier"             ,Bool               ( false         )),
    OPTION("showCrosshairLines"          ,Bool               ( false         )),
    OPTION("squareSelectionHandles"      ,Bool               ( false         )),
    OPTION("autoCloseIdleDaemon"         ,Bool               ( false         )),
#if defined(Q_OS_WIN)
    OPTION("startupLaunch"               ,Bool               ( true          )),
    OPTION("replaceSnippingTool"         ,Bool               ( true          )),
#else
    OPTION("startupLaunch"               ,Bool               ( false         )),
    OPTION("replaceSnippingTool"         ,Bool               ( false         )),
#endif
    OPTION("showStartupLaunchMessage"    ,Bool               ( true          )),
    OPTION("showQuitPrompt"              ,Bool               ( false         )),
    OPTION("copyURLAfterUpload"          ,Bool               ( true          )),
    OPTION("copyPathAfterSave"           ,Bool               ( false         )),
    OPTION("antialiasingPinZoom"         ,Bool               ( true          )),
    OPTION("pinShadow"                   ,Bool               ( true          )),
    OPTION("useJpgForClipboard"          ,Bool               ( false         )),
#if defined(Q_OS_MACOS)
    OPTION("useNativeFullscreen"         ,Bool               ( false         )),
#endif
    OPTION("uploadWithoutConfirmation"   ,Bool               ( false         )),
    OPTION("saveAfterCopy"               ,Bool               ( false         )),
    OPTION("savePath"                    ,ExistingDir        (               )),
    OPTION("savePathFixed"               ,Bool               ( false         )),
    OPTION("saveAsFileExtension"         ,SaveFileExtension  (               )),
    OPTION("saveLastRegion"              ,Bool               ( false         )),
    OPTION("saveLastRegionOnCancel"      ,Bool               ( false         )),
    OPTION("ignoreWholeScreenLastRegion" ,Bool               ( false         )),
    OPTION("uploadHistoryMax"            ,LowerBoundedInt    ( 0, 25         )),
    OPTION("undoLimit"                   ,BoundedInt         ( 0, 999, 100   )),
    // Interface tab
    OPTION("uiLanguage"                  ,String             ( "auto"        )),
    OPTION("uiColor"                     ,Color              ( {2, 132, 199} )),
    OPTION("contrastUiColor"             ,Color              ( {18, 18, 20}  )),
    OPTION("contrastOpacity"             ,BoundedInt         ( 0, 255, 190   )),
    OPTION("buttons"                     ,ButtonList         ( {}            )),
    // Filename Editor tab
    OPTION("filenamePattern"             ,FilenamePattern    ( {}            )),
    // Others
    // drawThickness shared by Pencil, Line, Arrow, Rectangular Selection, Circle
    OPTION("drawThickness"               ,LowerBoundedInt    ( 1, 3          )),
    OPTION("drawFontSize"                ,LowerBoundedInt    ( 1, 8          )),
    OPTION("drawTextShadow"              ,Bool               ( true          )),
    OPTION("drawCircleCounterSize"       ,LowerBoundedInt    ( 1, 1          )),
    OPTION("drawCircleCounterOutline"    ,Bool               ( true          )),
    OPTION("drawPixelateSize"            ,LowerBoundedInt    ( 1, 2          )),
    OPTION("drawRectangleSize"           ,LowerBoundedInt    ( 1, 1          )),
    OPTION("drawMarkerSize"              ,LowerBoundedInt    ( 1, 5          )),
    OPTION("drawColor"                   ,Color              ( Qt::red       )),
    // Per-tool colors fall back to drawColor until they are set explicitly,
    // so existing configurations keep their current appearance.
    OPTION("drawTextColor"               ,Color              ( Qt::red       )),
    OPTION("drawRectangleColor"          ,Color              ( Qt::red       )),
    OPTION("drawMarkerColor"             ,Color              ( Qt::red       )),
    OPTION("drawPixelateColor"           ,Color              ( Qt::red       )),
    OPTION("drawCircleCounterColor"      ,Color              ( Qt::red       )),
    OPTION("userColors"                  ,UserColors         ( 3, 17         )),
    OPTION("ignoreUpdateToVersion"       ,String             ( ""            )),
    OPTION("keepOpenAppLauncher"         ,Bool               ( false         )),
    OPTION("openWithDefaultApp"          ,String             ( ""            )),
    OPTION("instantCaptureUseLastRegion" ,Bool               ( false         )),
    OPTION("instantCaptureSave"          ,Bool               ( false         )),
    OPTION("fontFamily"                  ,String             ( ""            )),
    // PREDEFINED_COLOR_PALETTE_LARGE is defined in src/CMakeList.txt file and can be overwritten in GitHub actions
    OPTION("predefinedColorPaletteLarge", Bool               ( PREDEFINED_COLOR_PALETTE_LARGE )),
    // NOTE: If another tool size is added besides drawThickness and
    // drawFontSize, remember to update ConfigHandler::toolSize
    OPTION("copyOnDoubleClick"           ,Bool               ( false         )),
    OPTION("uploadClientSecret"          ,String             ( ""               )),
    OPTION("showSelectionGeometry"       , BoundedInt        ( 0, 5, 4       )),
    OPTION("showSelectionGeometryHideTime", BoundedInt       ( 0, 600000, 3000 )),
    OPTION("jpegQuality"                 , BoundedInt        ( 0,100,75      )),
    OPTION("reverseArrow"                ,Bool               ( false         )),
    OPTION("arrowStyle"                  ,BoundedInt         ( 0, 1, 0       )),
    OPTION("insecurePixelate"            ,Bool               ( false         )),
    OPTION("arrowMoveStep"               ,BoundedInt         ( 1, 200, 1     )),
    OPTION("arrowResizeStep"             ,BoundedInt         ( 1, 200, 1     )),
#if defined(Q_OS_WIN)
    // Audit R5: ignorePrntScrForcesSnipping was registered (and passed
    // semantic checks) but never read anywhere -- a dead knob. It is
    // removed from the recognized options; a stale INI key is now
    // reported as unrecognized by the config resolver instead of
    // silently doing nothing. The getter/setter is kept for source
    // compatibility but no longer has a backing option.
#endif
#if !defined(Q_OS_MACOS)
    // Auto-select the monitor under the cursor instead of showing
    // the monitor selection UI. Not supported on Wayland.
#if defined(Q_OS_WIN)
    OPTION("captureActiveMonitor"         ,Bool               ( true          )),
#else
    OPTION("captureActiveMonitor"         ,Bool               ( false         )),
#endif
#endif
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // Bypass freedesktop portal and use Qt's native X11
    // screenshot method. Intended for WMs without xdg-desktop-portal.
    OPTION("useX11LegacyScreenshot"      ,Bool               ( false         )),
#endif
};

static QMap<QString, QSharedPointer<KeySequence>> recognizedShortcuts = {
//           NAME                           DEFAULT_SHORTCUT
    SHORTCUT("TYPE_PENCIL"              ,   "P"                     ),
    SHORTCUT("TYPE_DRAWER"              ,   "D"                     ),
    SHORTCUT("TYPE_ARROW"               ,   "A"                     ),
    SHORTCUT("TYPE_SELECTION"           ,   "S"                     ),
    SHORTCUT("TYPE_RECTANGLE"           ,   "R"                     ),
    SHORTCUT("TYPE_CIRCLE"              ,   "C"                     ),
    SHORTCUT("TYPE_MARKER"              ,   "M"                     ),
    SHORTCUT("TYPE_MOVESELECTION"       ,   "Ctrl+M"                ),
    SHORTCUT("TYPE_UNDO"                ,   "Ctrl+Z"                ),
    SHORTCUT("TYPE_COPY"                ,   "Ctrl+C"                ),
    SHORTCUT("TYPE_SAVE"                ,   "Ctrl+S"                ),
    SHORTCUT("TYPE_ACCEPT"              ,   "Return"                ),
    SHORTCUT("TYPE_EXIT"                ,   "Ctrl+Q"                ),
    SHORTCUT("TYPE_CANCEL"              ,   "Ctrl+Backspace"        ),
#ifdef ENABLE_IMGUR
    SHORTCUT("TYPE_IMAGEUPLOADER"       ,                           ),
#endif
#if !defined(Q_OS_MACOS)
    SHORTCUT("TYPE_OPEN_APP"            ,   "Ctrl+O"                ),
#endif
    SHORTCUT("TYPE_PIXELATE"            ,   "B"                     ),
    SHORTCUT("TYPE_INVERT"              ,   "I"                     ),
    SHORTCUT("TYPE_REDO"                ,   "Ctrl+Shift+Z"          ),
    SHORTCUT("TYPE_TEXT"                ,   "T"                     ),
    SHORTCUT("TYPE_SELECT"              ,   "V"                     ),
    SHORTCUT("TYPE_TOGGLE_PANEL"        ,   "Space"                 ),
    SHORTCUT("TYPE_GRAB_COLOR"          ,   "G"                     ),
    SHORTCUT("TYPE_RESIZE_LEFT"         ,   "Shift+Left"            ),
    SHORTCUT("TYPE_RESIZE_RIGHT"        ,   "Shift+Right"           ),
    SHORTCUT("TYPE_RESIZE_UP"           ,   "Shift+Up"              ),
    SHORTCUT("TYPE_RESIZE_DOWN"         ,   "Shift+Down"            ),
    SHORTCUT("TYPE_SYM_RESIZE_LEFT"     ,   "Ctrl+Shift+Left"       ),
    SHORTCUT("TYPE_SYM_RESIZE_RIGHT"    ,   "Ctrl+Shift+Right"      ),
    SHORTCUT("TYPE_SYM_RESIZE_UP"       ,   "Ctrl+Shift+Up"         ),
    SHORTCUT("TYPE_SYM_RESIZE_DOWN"     ,   "Ctrl+Shift+Down"       ),
    SHORTCUT("TYPE_SELECT_ALL"          ,   "Ctrl+A"                ),
    SHORTCUT("TYPE_MOVE_LEFT"           ,   "Left"                  ),
    SHORTCUT("TYPE_MOVE_RIGHT"          ,   "Right"                 ),
    SHORTCUT("TYPE_MOVE_UP"             ,   "Up"                    ),
    SHORTCUT("TYPE_MOVE_DOWN"           ,   "Down"                  ),
    SHORTCUT("TYPE_COMMIT_CURRENT_TOOL" ,   "Ctrl+Return"           ),
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    SHORTCUT("TAKE_SCREENSHOT_INSTANT"  ,                           ),
    SHORTCUT("TAKE_SCREENSHOT_NO_OVERLAY",                          ),
#endif
#if defined(Q_OS_WIN)
    SHORTCUT("TAKE_SCREENSHOT"          ,   "Meta+Shift+x"          ),
#endif
#if defined(Q_OS_MACOS)
    SHORTCUT("TYPE_DELETE_CURRENT_TOOL" ,   "Backspace"             ),
    SHORTCUT("TAKE_SCREENSHOT"          ,   "Ctrl+Shift+X"          ),
    SHORTCUT("SCREENSHOT_HISTORY"       ,   "Alt+Shift+X"           ),
#else
    SHORTCUT("TYPE_DELETE_CURRENT_TOOL" ,   "Delete"                ),
#endif
    SHORTCUT("TYPE_PIN"                 ,   "Ctrl+P"                ),
    SHORTCUT("TYPE_SIZEINCREASE"        ,   "+"                     ),
    SHORTCUT("TYPE_SIZEDECREASE"        ,   "-"                     ),
    SHORTCUT("TYPE_CIRCLECOUNT"         ,   "N"                     ),
    SHORTCUT("TYPE_CLOSE_ACTIVE_PIN_WINDOW"      ,   "Ctrl+Q"                ),
};
// clang-format on

// CLASS CONFIGHANDLER

ConfigHandler::ConfigHandler(const QString& filePath)
  : m_settings(filePath, QSettings::IniFormat)
  , m_explicitFile(true)
{
    // Audit R3: an explicitly-file-backed handler is validation-only
    // (config import). It must not install the watcher/timer or touch
    // error state for the live config.
}

ConfigHandler::ConfigHandler()
#ifndef USE_PORTABLE_CONFIG
  // qApp may be null before QApplication exists; fall back to the literal
  // names set in main() instead of dereferencing it.
  : m_settings(
      QSettings::IniFormat,
      QSettings::UserScope,
      qApp != nullptr ? qApp->organizationName() : QStringLiteral("flameshot"),
      qApp != nullptr ? qApp->applicationName() : QStringLiteral("flameshot"))
#else
  // qApp may be null pre-init; applicationDirPath needs it, so fall back to
  // the current directory's flameshot.ini in that (latent) case.
  : m_settings(qApp != nullptr ? qApp->applicationDirPath() + "/flameshot.ini"
                               : QStringLiteral("flameshot.ini"),
               QSettings::IniFormat)
#endif
{
    // A null qApp (static init before QCoreApplication exists) must not
    // dereference: fall back to an unnamed settings object. CODING_STANDARDS
    // forbids pre-init QCoreApplication calls; construction with an empty
    // org/app name simply yields no file until a real instance overwrites
    // it on the next construction.
    // Audit D6: if the FIRST construction happens before qApp exists, the
    // watcher/timer setup below would latch against an empty org/app path
    // and never re-run - fileChanged (which hotkey re-registration and the
    // config resolver depend on) would silently never fire. Skip setup
    // entirely while pre-init; the first real construction retries it.
    static bool firstInitialization = true;
    if (firstInitialization && qApp != nullptr) {
        // check for error every time the file changes
        m_configWatcher.reset(new QFileSystemWatcher());
        // Re-arm firstInitialization at teardown: main() deletes the
        // QCoreApplication and creates a QApplication for GUI modes, and the
        // watcher/timer statics are reset here while the flag stayed latched,
        // so fileChanged (hotkey re-registration, error re-check, cache
        // invalidation) never fired again in that process.
        qAddPostRoutine([]() {
            ConfigHandler::m_configWatcher.reset();
            firstInitialization = true;
        });
        m_errorCheckTimer.reset(new QTimer());
        m_errorCheckTimer->setSingleShot(true);
        m_errorCheckTimer->setInterval(150);
        qAddPostRoutine([]() {
            ConfigHandler::m_errorCheckTimer.reset();
            firstInitialization = true;
        });
        connect(m_errorCheckTimer.data(),
                &QTimer::timeout,
                m_errorCheckTimer.data(),
                []() { ConfigHandler().checkAndHandleError(); });
        ensureFileWatched();
        // Audit (runtimeconfig): editors that save via temp-file+rename
        // (atomic save) replace the inode; a file-only inotify watch follows
        // the old inode and is dropped, so fileChanged silently stops firing
        // for the process lifetime. Also watch the parent directory and
        // re-arm the file watch (and fire the same change handling) whenever
        // the directory reports the config appearing/changing.
        {
            const QString configDir =
              QFileInfo(m_settings.fileName()).absolutePath();
            if (!configDir.isEmpty() &&
                !m_configWatcher->directories().contains(configDir)) {
                m_configWatcher->addPath(configDir);
            }
        }
        // Track the last-seen config state so directory-only events (temp
        // files, unrelated entries) don't fire spurious fileChanged.
        static QDateTime s_lastSeenMtime;
        static qint64 s_lastSeenSize = -1;
        static bool s_lastSeenExists = false;
        QObject::connect(
          m_configWatcher.data(),
          &QFileSystemWatcher::directoryChanged,
          m_configWatcher.data(),
          [](const QString& dirPath) {
              const QString settingsFile = getInstance()->m_settings.fileName();
              const QString configFile =
                QDir(dirPath).filePath(QFileInfo(settingsFile).fileName());
              const QFileInfo info(configFile);
              const QDateTime mtime =
                info.exists() ? info.lastModified() : QDateTime();
              const qint64 sz = info.exists() ? info.size() : -1;
              if (info.exists() == s_lastSeenExists &&
                  mtime == s_lastSeenMtime && sz == s_lastSeenSize &&
                  !info.exists()) {
                  return; // still absent: nothing changed
              }
              if (info.exists() == s_lastSeenExists &&
                  mtime == s_lastSeenMtime && sz == s_lastSeenSize) {
                  return; // unchanged content: temp/unrelated entry
              }
              s_lastSeenExists = info.exists();
              s_lastSeenMtime = mtime;
              s_lastSeenSize = sz;
              ConfigHandler().ensureFileWatched();
              // Same handling as a direct file change.
              m_configErrorsChecked = false;
              emit getInstance()->fileChanged();
              if (m_skipNextErrorCheck) {
                  m_skipNextErrorCheck = false;
                  return;
              }
              m_errorCheckTimer->start();
          });
        // The context must outlive this first construction: ConfigHandler is
        // often a temporary, and everything the lambda touches is static.
        QObject::connect(m_configWatcher.data(),
                         &QFileSystemWatcher::fileChanged,
                         m_configWatcher.data(),
                         [](const QString& fileName) {
                             // A config change may fix (or introduce) an
                             // error, so the cached validation is stale.
                             m_configErrorsChecked = false;
                             emit getInstance()->fileChanged();

                             if (QFile(fileName).exists()) {
                                 m_configWatcher->addPath(fileName);
                             }
                             if (m_skipNextErrorCheck) {
                                 m_skipNextErrorCheck = false;
                                 return;
                             }
                             // Coalesce bursts (tool-size wheel ticks write
                             // on every step) into one validation pass.
                             m_errorCheckTimer->start();
                             if (!QFile(fileName).exists()) {
                                 // File watcher stops watching a deleted file.
                                 // Next time the config is accessed, force it
                                 // to check for errors (and watch again).
                                 m_errorCheckPending = true;
                             }
                         });
        firstInitialization = false;
    }
}

/// Serves as an object to which slots can be connected.
ConfigHandler* ConfigHandler::getInstance()
{
    static ConfigHandler config;
    return &config;
}

// SPECIAL CASES

bool ConfigHandler::startupLaunch()
{
    // Audit F10: this getter used to write the Run key / App Paths entry
    // whenever config and registry disagreed, so merely opening Settings
    // (which calls it on every fileChanged refresh) rewrote registry
    // entries. The getter is now pure; reconcile explicitly via
    // ensureStartupLaunchFromConfig() at startup and on toggle.
    return value(QStringLiteral("startupLaunch")).toBool();
}

void ConfigHandler::ensureStartupLaunchFromConfig()
{
    const bool res = value(QStringLiteral("startupLaunch")).toBool();
#if defined(Q_OS_WIN)
    if (res || hasLegacyRunEntry()) {
        ensureStartupLaunch(res);
    }
#else
    if (res != verifyLaunchFile()) {
        setStartupLaunch(res);
    }
#endif
}

void ConfigHandler::setStartupLaunch(const bool start)
{
#if defined(Q_OS_WIN)
    if (start == value(QStringLiteral("startupLaunch")).toBool() &&
        verifyLaunchFile() == start && !hasLegacyRunEntry()) {
        return;
    }
#else
    if (start == value(QStringLiteral("startupLaunch")).toBool()) {
        return;
    }
#endif
    ensureStartupLaunch(start);
}

void ConfigHandler::ensureStartupLaunch(const bool start)
{
    // Tests use QStandardPaths test mode; never let a test binary overwrite
    // the real startup entry and its app icon in Windows Settings.
    if (QStandardPaths::isTestModeEnabled()) {
        return;
    }
    if (start != value(QStringLiteral("startupLaunch")).toBool()) {
        setValue(QStringLiteral("startupLaunch"), start);
    }
#if defined(Q_OS_MACOS)
    /* TODO - there should be more correct way via API, but didn't find it
     without extra dependencies, there should be something like that:
     https://stackoverflow.com/questions/3358410/programmatically-run-at-startup-on-mac-os-x
     But files with this features differs on different MacOS versions and it
     doesn't work not on a BigSur at lease.
     */
    QProcess process;
    if (start) {
        process.start("osascript",
                      QStringList()
                        << "-e"
                        << "tell application \"System Events\" to make login "
                           "item at end with properties {name: "
                           "\"Flameshot\",path:\"/Applications/"
                           "flameshot.app\", hidden:false}");
    } else {
        process.start("osascript",
                      QStringList() << "-e"
                                    << "tell application \"System Events\" to "
                                       "delete login item \"Flameshot\"");
    }
    if (!process.waitForFinished(5000)) {
        qWarning() << "Unable to change login items, error:"
                   << process.errorString();
    } else if (process.exitStatus() != QProcess::NormalExit ||
               process.exitCode() != 0) {
        qWarning() << "Unable to change login items, error:"
                   << process.readAll();
    }
#elif defined(Q_OS_UNIX)
    QString path =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
      "/autostart/";
    QDir autostartDir(path);
    if (!autostartDir.exists()) {
        autostartDir.mkpath(".");
    }

    QFile file(path + "Flameshot.desktop");
    if (start) {
        if (file.open(QIODevice::WriteOnly)) {
            QByteArray data("[Desktop Entry]\nName=flameshot\nIcon=flameshot"
                            "\nExec=flameshot\nTerminal=false\nType=Application"
                            "\nX-GNOME-Autostart-enabled=true\n");
            file.write(data);
        }
    } else {
        file.remove();
    }
#elif defined(Q_OS_WIN)
    QSettings bootUpSettings(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
      QSettings::NativeFormat);
    // set workdir for flameshot on startup
    QSettings bootUpPath(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App "
      "Paths",
      QSettings::NativeFormat);
    // remove legacy entry if it points to this binary to avoid duplicate
    // process launch
    if (hasLegacyRunEntry()) {
        bootUpSettings.remove("Flameshot");
    }

    if (start) {
        QString app_path =
          QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        if (!app_path.isEmpty()) {
            QString quotedPath = QStringLiteral("\"%1\"").arg(app_path);
            bootUpSettings.setValue("SlickShot", quotedPath);

            // set application workdir and default executable path
            bootUpPath.beginGroup("flameshot.exe");
            bootUpPath.setValue("Default", app_path);
            bootUpPath.setValue(
              "Path",
              QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
            bootUpPath.endGroup();
        }
    } else {
        bootUpSettings.remove("SlickShot");

        // remove application workdir (both values written on enable)
        bootUpPath.beginGroup("flameshot.exe");
        bootUpPath.remove("Default");
        bootUpPath.remove("Path");
        bootUpPath.endGroup();
    }
#endif
}

void ConfigHandler::setAllTheButtons()
{
    QList<CaptureTool::Type> buttonlist =
      CaptureToolButton::getIterableButtonTypes();
    setValue(QStringLiteral("buttons"), QVariant::fromValue(buttonlist));
}

void ConfigHandler::setToolSize(CaptureTool::Type toolType, int size)
{
    if (toolType == CaptureTool::TYPE_TEXT) {
        setDrawFontSize(size);
    } else if (toolType == CaptureTool::TYPE_RECTANGLE) {
        setDrawRectangleSize(size);
    } else if (toolType == CaptureTool::TYPE_MARKER) {
        setDrawMarkerSize(size);
    } else if (toolType == CaptureTool::TYPE_PIXELATE) {
        setDrawPixelateSize(size);
    } else if (toolType == CaptureTool::TYPE_CIRCLECOUNT) {
        setDrawCircleCounterSize(size);
    } else {
        // All other tools are sharing the same size. CaptureTool::NONE lands
        // here too: no tool button is active, but the size still belongs to
        // the shared bucket, which is what toolSize() returns for NONE.
        setDrawThickness(size);
    }
}

int ConfigHandler::toolSize(CaptureTool::Type toolType)
{
    // The draw* sizes are LowerBoundedInt, so a hand-edited config can
    // carry an unbounded value (e.g. drawThickness=5000). Clamp on the way
    // out so consumers never paint huge strokes; the stored option stays
    // lower-bounded so the resolver does not flag the file as an error and
    // the next legitimate write replaces the oversized value.
    constexpr int kMaxToolSize = 50;
    int size;
    if (toolType == CaptureTool::TYPE_TEXT) {
        size = drawFontSize();
    } else if (toolType == CaptureTool::TYPE_RECTANGLE) {
        size = drawRectangleSize();
    } else if (toolType == CaptureTool::TYPE_MARKER) {
        size = drawMarkerSize();
    } else if (toolType == CaptureTool::TYPE_PIXELATE) {
        size = drawPixelateSize();
    } else if (toolType == CaptureTool::TYPE_CIRCLECOUNT) {
        size = drawCircleCounterSize();
    } else {
        // All other tools are sharing the same size
        size = drawThickness();
    }
    return qBound(1, size, kMaxToolSize);
}

QColor ConfigHandler::colorForKey(const QString& key)
{
    if (!m_settings.contains(key)) {
        return drawColor();
    }
    return value(key).value<QColor>();
}

void ConfigHandler::setToolColor(CaptureTool::Type toolType,
                                 const QColor& color)
{
    switch (toolType) {
        case CaptureTool::TYPE_TEXT:
            setDrawTextColor(color);
            break;
        case CaptureTool::TYPE_RECTANGLE:
            setDrawRectangleColor(color);
            break;
        case CaptureTool::TYPE_MARKER:
            setDrawMarkerColor(color);
            break;
        case CaptureTool::TYPE_PIXELATE:
            setDrawPixelateColor(color);
            break;
        case CaptureTool::TYPE_CIRCLECOUNT:
            setDrawCircleCounterColor(color);
            break;
        default:
            // All other tools keep sharing the global color.
            setDrawColor(color);
            break;
    }
}

QColor ConfigHandler::toolColor(CaptureTool::Type toolType)
{
    switch (toolType) {
        case CaptureTool::TYPE_TEXT:
            return colorForKey(QStringLiteral("drawTextColor"));
        case CaptureTool::TYPE_RECTANGLE:
            return colorForKey(QStringLiteral("drawRectangleColor"));
        case CaptureTool::TYPE_MARKER:
            return colorForKey(QStringLiteral("drawMarkerColor"));
        case CaptureTool::TYPE_PIXELATE:
            return colorForKey(QStringLiteral("drawPixelateColor"));
        case CaptureTool::TYPE_CIRCLECOUNT:
            return colorForKey(QStringLiteral("drawCircleCounterColor"));
        default:
            return drawColor();
    }
}

// DEFAULTS

QString ConfigHandler::filenamePatternDefault()
{
    return QStringLiteral("%F_%H-%M");
}

void ConfigHandler::setDefaultSettings()
{
    for (const auto& key : m_settings.allKeys()) {
        if (isShortcut(key)) {
            // Do not reset Shortcuts
            continue;
        }
        m_settings.remove(key);
    }
    m_settings.sync();
}

QString ConfigHandler::configFilePath() const
{
    return m_settings.fileName();
}

// GENERIC GETTERS AND SETTERS

bool ConfigHandler::setShortcut(const QString& actionName,
                                const QString& shortcut)
{
    qDebug() << actionName;
    static QVector<QKeySequence> reservedShortcuts = {
#if defined(Q_OS_MACOS)
        Qt::CTRL | Qt::Key_Backspace,
        Qt::Key_Escape,
#else
        Qt::Key_Backspace,
        Qt::Key_Escape,
#endif
    };

    // Per-key gate only (see setValue): a broken non-shortcut key must not
    // make every shortcut edit fail. The shortcut's own value is validated
    // by the reserved/duplicate checks below.
    if (hasError()) {
        const QString setting = CONFIG_GROUP_SHORTCUTS "/" + actionName;
        if (m_settings.contains(setting) &&
            !KeySequence().check(m_settings.value(setting))) {
            qWarning() << "ConfigHandler: shortcut" << actionName
                       << "not written; its current value is invalid";
            return false;
        }
    }

    bool errorFlag = false;

    m_settings.beginGroup(CONFIG_GROUP_SHORTCUTS);
    if (shortcut.isEmpty()) {
        setValue(actionName, "");
    } else if (reservedShortcuts.contains(QKeySequence(shortcut))) {
        // do not allow to set reserved shortcuts
        errorFlag = true;
    } else {
        errorFlag = false;
        // Make no difference for Return and Enter keys
        QString newShortcut = KeySequence().value(shortcut).toString();
        for (auto& otherAction : m_settings.allKeys()) {
            if (actionName == otherAction) {
                continue;
            }
            QString existingShortcut =
              KeySequence().value(m_settings.value(otherAction)).toString();
            if (newShortcut == existingShortcut) {
                errorFlag = true;
                goto done;
            }
        }
        m_settings.setValue(actionName, KeySequence().value(shortcut));
        // Audit (L5): flush with the same rationale as setValue() -- a
        // long-lived ConfigHandler must not lose a shortcut edit to a
        // crash before its QSettings destructs.
        m_settings.sync();
    }
done:
    m_settings.endGroup();
    return !errorFlag;
}

QString ConfigHandler::shortcut(const QString& actionName)
{
    QString setting = CONFIG_GROUP_SHORTCUTS "/" + actionName;
    QString shortcut = value(setting).toString();
    if (!m_settings.contains(setting)) {
        // The action uses a shortcut that is a flameshot default
        // (not set explicitly by user)
        m_settings.beginGroup(CONFIG_GROUP_SHORTCUTS);
        for (auto& otherAction : m_settings.allKeys()) {
            // Audit: compare processed values on both sides. The stored
            // spelling ("Enter") differs from the processed default
            // ("Return"), so a raw comparison missed Enter/Return
            // duplicates and left two actions bound to the same chord.
            if (KeySequence().value(m_settings.value(otherAction)).toString() ==
                shortcut) {
                // We found an explicit shortcut - it will take precedence
                m_settings.endGroup();
                return {};
            }
        }
        m_settings.endGroup();
    }
    return shortcut;
}

void ConfigHandler::setValue(const QString& key, const QVariant& value)
{
    assertKeyRecognized(key);
    auto handler = valueHandler(key);
    if (!handler) {
        setErrorState(true);
        return;
    }
    // Audit: one bad key must not block every config write. Reads already
    // degrade per key (value() falls back per key); the old blanket
    // hasError() gate silently dropped unrelated writes (tool size/color
    // persistence, shortcut edits) whenever ANY key was broken.
    //
    // Per-key gate: refused only when THIS write's own value fails the
    // key's semantic check (writing garbage must not land), and logged by
    // name. A valid new value for a currently-broken key is allowed - it
    // is exactly how the key gets repaired; blocking it would make the
    // error state unfixable through the API.
    if (!handler->check(handler->representation(value))) {
        qWarning() << "ConfigHandler: not writing" << key
                   << "because the new value is invalid";
        return;
    }
    // don't let the file watcher initiate another error check
    m_skipNextErrorCheck = true;
    auto val = handler->representation(value);
    m_settings.setValue(key, val);
    // Audit (L5): flush now instead of relying on the QSettings destructor.
    // Long-lived instances (e.g. CaptureWidget::m_config, whose tool
    // size/color persists are debounced in flushPersistToolSettings) would
    // otherwise lose pending writes to a crash; the debounced call sites
    // already coalesce rapid changes, so the sync stays off the hot path.
    m_settings.sync();
}

QVariant ConfigHandler::value(const QString& key) const
{
    assertKeyRecognized(key);

    auto val = m_settings.value(key);

    auto handler = valueHandler(key);
    if (!handler) {
        setErrorState(true);
        return {};
    }

    // Check the value for semantic errors. Fall back for this key only: one
    // bad key must not poison every other getter in the process.
    if (val.isValid() && !handler->check(val)) {
        setErrorState(true);
        return handler->fallback();
    }

    return handler->value(val);
}

void ConfigHandler::remove(const QString& key)
{
    m_settings.remove(key);
    // Audit (L5/D3): flush with the same rationale as setValue() (parity;
    // today's callers are temporaries whose destructors already flush).
    m_settings.sync();
}

void ConfigHandler::resetValue(const QString& key)
{
    auto handler = valueHandler(key);
    if (!handler) {
        setErrorState(true);
        return;
    }
    m_settings.setValue(key, handler->fallback());
    // Audit (L5): same durability rationale as setValue().
    m_settings.sync();
}

QSet<QString>& ConfigHandler::recognizedGeneralOptions()
{
    static QSet<QString> options = []() {
        auto keys = ::recognizedGeneralOptions.keys();
        return QSet<QString>(keys.begin(), keys.end());
    }();
    return options;
}

QSet<QString>& ConfigHandler::recognizedShortcutNames()
{
    static QSet<QString> names = []() {
        auto keys = recognizedShortcuts.keys();
        return QSet<QString>(keys.begin(), keys.end());
    }();
    return names;
}

/**
 * @brief Return keys from group `group`.
 * Use CONFIG_GROUP_GENERAL (General) for general settings.
 */
QSet<QString> ConfigHandler::keysFromGroup(const QString& group) const
{
    QSet<QString> keys;
    for (const QString& key : m_settings.allKeys()) {
        if (group == CONFIG_GROUP_GENERAL && !key.contains('/')) {
            keys.insert(key);
        } else if (key.startsWith(group + "/")) {
            keys.insert(baseName(key));
        }
    }
    return keys;
}

// ERROR HANDLING

bool ConfigHandler::checkForErrors(AbstractLogger* log) const
{
    return checkUnrecognizedSettings(log) && checkShortcutConflicts(log) &&
           checkSemantics(log);
}

/**
 * @brief Parse the config to find settings with unrecognized names.
 * @return Whether the config passes this check.
 *
 * @note An unrecognized option is one that is not included in
 * `recognizedGeneralOptions` or `recognizedShortcutNames` depending on the
 * group the option belongs to.
 */
bool ConfigHandler::checkUnrecognizedSettings(AbstractLogger* log,
                                              QList<QString>* offenders) const
{
    // sort the config keys by group
    QSet<QString> generalKeys = keysFromGroup(CONFIG_GROUP_GENERAL),
                  shortcutKeys = keysFromGroup(CONFIG_GROUP_SHORTCUTS),
                  recognizedGeneralKeys = recognizedGeneralOptions(),
                  recognizedShortcutKeys = recognizedShortcutNames();

    // subtract recognized keys
    generalKeys.subtract(recognizedGeneralKeys);
    shortcutKeys.subtract(recognizedShortcutKeys);

    // what is left are the unrecognized keys - hopefully empty
    bool ok = generalKeys.isEmpty() && shortcutKeys.isEmpty();
    if (log != nullptr || offenders != nullptr) {
        for (const QString& key : generalKeys) {
            if (log) {
                *log << tr("Unrecognized setting: '%1'\n").arg(key);
            }
            if (offenders) {
                offenders->append(key);
            }
        }
        for (const QString& key : shortcutKeys) {
            if (log) {
                *log << tr("Unrecognized shortcut name: '%1'.\n").arg(key);
            }
            if (offenders) {
                offenders->append(CONFIG_GROUP_SHORTCUTS "/" + key);
            }
        }
    }
    return ok;
}

/**
 * @brief Check if there are multiple actions with the same shortcut.
 * @return Whether the config passes this check.
 *
 * @note It is not considered a conflict if action A uses shortcut S because it
 * is the flameshot default (not because the user explicitly configured it), and
 * action B uses the same shortcut.
 */
bool ConfigHandler::checkShortcutConflicts(AbstractLogger* log) const
{
    bool ok = true;
    m_settings.beginGroup(CONFIG_GROUP_SHORTCUTS);
    QStringList shortcuts = m_settings.allKeys();
    QStringList reportedInLog;
    for (auto key1 = shortcuts.begin(); key1 != shortcuts.end(); ++key1) {
        for (auto key2 = key1 + 1; key2 != shortcuts.end(); ++key2) {
            // values stored in variables are useful when running debugger
            // Audit: compare processed values on both sides. The stored
            // spelling ("Enter") differs from the processed default
            // ("Return"), so the old raw-string comparison missed
            // Enter/Return duplicates (mirrors shortcut() above).
            QString value1 =
                      KeySequence().value(m_settings.value(*key1)).toString(),
                    value2 =
                      KeySequence().value(m_settings.value(*key2)).toString();
            // The check will pass if:
            // - one shortcut is empty (the action doesn't use a shortcut)
            // - or one of the settings is not found in m_settings, i.e.
            //   user wants to use flameshot's default shortcut for the action
            // - or the shortcuts for both actions are different
            if (!(value1.isEmpty() || !m_settings.contains(*key1) ||
                  !m_settings.contains(*key2) || value1 != value2)) {
                ok = false;
                if (log == nullptr) {
                    break;
                } else if (!reportedInLog.contains(*key1) && // No duplicate
                           !reportedInLog.contains(*key2)) { // log entries
                    reportedInLog.append(*key1);
                    reportedInLog.append(*key2);
                    *log << tr("Shortcut conflict: '%1' and '%2' "
                               "have the same shortcut: %3\n")
                              .arg(*key1, *key2, value1);
                }
            }
        }
    }
    m_settings.endGroup();
    return ok;
}

/**
 * @brief Check each config value semantically.
 * @param log Destination for error log output.
 * @param offenders Destination for the semantically invalid keys.
 * @return Whether the config passes this check.
 */
bool ConfigHandler::checkSemantics(AbstractLogger* log,
                                   QList<QString>* offenders) const
{
    QStringList allKeys = m_settings.allKeys();
    bool ok = true;
    for (const QString& key : allKeys) {
        // Test if the key is recognized
        if (!recognizedGeneralOptions().contains(key) &&
            (!isShortcut(key) ||
             !recognizedShortcutNames().contains(baseName(key)))) {
            continue;
        }
        QVariant val = m_settings.value(key);
        auto valueHandler = this->valueHandler(key);
        if (val.isValid() && !valueHandler->check(val)) {
            // Key does not pass the check
            ok = false;
            if (log == nullptr && offenders == nullptr) {
                break;
            }
            if (log != nullptr) {
                *log << tr("Bad value in '%1'. Expected: %2\n")
                          .arg(key, valueHandler->expected());
            }
            if (offenders != nullptr) {
                offenders->append(key);
            }
        }
    }
    return ok;
}

/**
 * @brief Parse the configuration to find any errors in it.
 *
 * If the error state changes as a result of the check, it will perform the
 * appropriate action, e.g. notify the user.
 *
 * @see ConfigHandler::setErrorState for all the actions.
 */
void ConfigHandler::checkAndHandleError() const
{
    if (!QFile(m_settings.fileName()).exists()) {
        setErrorState(false);
    } else {
        setErrorState(!checkForErrors());
    }

    ensureFileWatched();
}

/**
 * @brief Update the tracked error state of the config.
 * @param error The new error state.
 *
 * The error state is tracked so that signals are not emitted and the user is
 * not spammed every time the config file changes. Instead, only changes in
 * error state get reported.
 */
void ConfigHandler::setErrorState(bool error) const
{
    bool hadError = m_hasError;
    m_hasError = error;
    // Notify user every time m_hasError changes
    if (!hadError && m_hasError) {
        QString msg = errorMessage();
        AbstractLogger::error() << msg;
        emit getInstance()->error();
    } else if (hadError && !m_hasError) {
        auto msg =
          tr("You have successfully resolved the configuration error.");
        AbstractLogger::info() << msg;
        emit getInstance()->errorResolved();
    }
}

/**
 * @brief Return if the config contains an error.
 *
 * If an error check is due, it will be performed.
 */
bool ConfigHandler::hasError() const
{
    if (m_errorCheckPending) {
        checkAndHandleError();
        m_errorCheckPending = false;
    }
    return m_hasError;
}

/**
 * @brief Return whether the config contains errors that still need resolving.
 *
 * The full validation suite is expensive, so it runs at most once per process.
 * The file watcher clears the cache whenever the config file changes.
 */
bool ConfigHandler::hasUnresolvedConfigErrors()
{
    if (!m_configErrorsChecked) {
        ConfigHandler config;
        m_hasUnresolvedConfigErrors =
          !config.checkUnrecognizedSettings() || !config.checkSemantics();
        m_configErrorsChecked = true;
    }
    return m_hasUnresolvedConfigErrors;
}

bool ConfigHandler::isValidConfigFile(const QString& filePath)
{
    // Audit R3: import validation. An explicit-file handler runs the
    // same unrecognized-key + semantic checks as the live config, so a
    // syntactically valid file carrying bad values is rejected up
    // front instead of bricking the next capture behind the resolver.
    ConfigHandler candidate(filePath);
    if (candidate.m_settings.status() != QSettings::NoError) {
        return false;
    }
    return candidate.checkUnrecognizedSettings() && candidate.checkSemantics();
}

/// Error message that can be used by other classes as well
QString ConfigHandler::errorMessage() const
{
    return tr(
      "The configuration contains an error. Open configuration to resolve.");
}

void ConfigHandler::ensureFileWatched() const
{
    QFile file(m_settings.fileName());
    if (!file.exists()) {
        QDir().mkpath(QFileInfo(m_settings.fileName()).absolutePath());
        // Append mode creates the file without truncating it if a concurrent
        // writer created it between exists() and open() (a 0-byte config).
        if (file.open(QFileDevice::WriteOnly | QFileDevice::Append)) {
            file.close();
        }
    }
    if (m_configWatcher != nullptr &&
        qApp != nullptr // ensures that the organization name can be accessed
    ) {
        // Re-add when missing (e.g. after an atomic-save rename dropped the
        // file watch), not only when the list is empty: a stale watch on a
        // replaced inode would otherwise block re-arming forever.
        if (!m_configWatcher->files().contains(m_settings.fileName())) {
            m_configWatcher->addPath(m_settings.fileName());
        }
        const QString configDir =
          QFileInfo(m_settings.fileName()).absolutePath();
        if (!configDir.isEmpty() &&
            !m_configWatcher->directories().contains(configDir)) {
            m_configWatcher->addPath(configDir);
        }
    }
}

/**
 * @brief Obtain a `ValueHandler` for the config option with the given key.
 * @return Smart pointer to the handler.
 *
 * @note If the key is from the CONFIG_GROUP_GENERAL (General) group, the
 * `recognizedGeneralOptions` map is looked up. If it is from
 * CONFIG_GROUP_SHORTCUTS (Shortcuts), a generic `KeySequence` value handler is
 * returned.
 */
QSharedPointer<ValueHandler> ConfigHandler::valueHandler(
  const QString& key) const
{
    QSharedPointer<ValueHandler> handler;
    if (isShortcut(key)) {
        handler = recognizedShortcuts.value(
          baseName(key), QSharedPointer<KeySequence>(new KeySequence()));
    } else { // General group
        handler = ::recognizedGeneralOptions.value(key);
    }
    return handler;
}

/**
 * This is used so that we can check if there is a mismatch between a config key
 * and its getter function.
 * Debug: throw an exception; Release: set error state
 */
void ConfigHandler::assertKeyRecognized(const QString& key) const
{
    bool recognized = isShortcut(key)
                        ? recognizedShortcutNames().contains(baseName(key))
                        : ::recognizedGeneralOptions.contains(key);
    if (!recognized) {
#if defined(QT_DEBUG)
        // This should never happen, but just in case
        throw std::logic_error(
          tr("Bad config key '%1' in ConfigHandler. Please report "
             "this as a bug.")
            .arg(key)
            .toStdString());
#else
        setErrorState(true);
#endif
    }
}

bool ConfigHandler::isShortcut(const QString& key) const
{
    return m_settings.group() == QStringLiteral(CONFIG_GROUP_SHORTCUTS) ||
           key.startsWith(QStringLiteral(CONFIG_GROUP_SHORTCUTS "/"));
}

QString ConfigHandler::baseName(const QString& key) const
{
    return QFileInfo(key).baseName();
}

// STATIC MEMBER DEFINITIONS

bool ConfigHandler::m_hasError = false;
bool ConfigHandler::m_errorCheckPending = true;
bool ConfigHandler::m_skipNextErrorCheck = false;
bool ConfigHandler::m_configErrorsChecked = false;
bool ConfigHandler::m_hasUnresolvedConfigErrors = false;

QSharedPointer<QFileSystemWatcher> ConfigHandler::m_configWatcher;
QSharedPointer<QTimer> ConfigHandler::m_errorCheckTimer;
