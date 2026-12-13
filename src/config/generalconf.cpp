// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "generalconf.h"
#include "utils/confighandler.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QImageWriter>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <QVBoxLayout>

GeneralConf::GeneralConf(QWidget* parent)
  : QWidget(parent)
  , m_historyConfirmationToDelete(nullptr)
  , m_undoLimit(nullptr)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setAlignment(Qt::AlignTop);

    // Scroll area adapts the size of the content on small screens.
    // It must be initialized before the checkboxes.
    initScrollArea();

    initAutostart();
    initAutoCloseIdleDaemon();
    initShowTrayIcon();
    initShowDesktopNotification();
    initShowAbortNotification();
#if !defined(DISABLE_UPDATE_CHECKER)
    initCheckForUpdates();
#endif
    initShowStartupLaunchMessage();
    initShowQuitPrompt();
    initAllowMultipleGuiInstances();
    initSaveLastRegion();
#if defined(Q_OS_WIN)
    initOpenWithDefaultApp();
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    initInstantCapture();
#endif
    initShowHelp();
    initShowSidePanelButton();
    initUseJpgForClipboard();
    initCopyOnDoubleClick();
    initSaveAfterCopy();
    initCopyPathAfterSave();
    initAntialiasingPinZoom();
    initPinShadow();
    initUndoLimit();
    initInsecurePixelate();
#if !defined(Q_OS_MACOS)
    initCaptureActiveMonitor();
#endif
#if defined(Q_OS_MACOS)
    initUseNativeFullscreen();
#endif
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    initUseX11LegacyScreenshot();
#endif
#ifdef ENABLE_IMGUR
    initCopyAndCloseAfterUpload();
    initUploadWithoutConfirmation();
    initHistoryConfirmationToDelete();
    initUploadHistoryMax();
    initUploadClientSecret();
#endif
    initPredefinedColorPaletteLarge();
    initShowSelectionGeometry();

    m_layout->addStretch();

    initShowMagnifier();
    initSquareMagnifier();
    initShowCrosshairLines();
    initSquareSelectionHandles();
    initJpegQuality();
    initArrowMoveStep();
    initArrowResizeStep();
    initReverseArrow();
    initDrawTextShadow();
    initDrawCircleCounterOutline();
    // this has to be at the end
    initConfigButtons();
    updateComponents();
}

void GeneralConf::_updateComponents(bool allowEmptySavePath)
{
    ConfigHandler config;
    m_helpMessage->setChecked(config.showHelp());
    m_sidePanelButton->setChecked(config.showSidePanelButton());
    m_sysNotifications->setChecked(config.showDesktopNotification());
    m_abortNotifications->setChecked(config.showAbortNotification());
    m_autostart->setChecked(config.startupLaunch());
    m_saveAfterCopy->setChecked(config.saveAfterCopy());
    m_copyPathAfterSave->setChecked(config.copyPathAfterSave());
    m_antialiasingPinZoom->setChecked(config.antialiasingPinZoom());
    m_pinShadow->setChecked(config.pinShadow());
    m_useJpgForClipboard->setChecked(config.useJpgForClipboard());
    m_copyOnDoubleClick->setChecked(config.copyOnDoubleClick());
#ifdef ENABLE_IMGUR
    m_uploadWithoutConfirmation->setChecked(config.uploadWithoutConfirmation());
    m_copyURLAfterUpload->setChecked(config.copyURLAfterUpload());
    m_historyConfirmationToDelete->setChecked(
      config.historyConfirmationToDelete());

    m_uploadHistoryMax->setValue(config.uploadHistoryMax());
#endif
#if !defined(DISABLE_UPDATE_CHECKER)
    m_checkForUpdates->setChecked(config.checkForUpdates());
#endif
    m_allowMultipleGuiInstances->setChecked(config.allowMultipleGuiInstances());
    m_showMagnifier->setChecked(config.showMagnifier());
    m_squareMagnifier->setChecked(config.squareMagnifier());
    m_showCrosshairLines->setChecked(config.showCrosshairLines());
    m_squareSelectionHandles->setChecked(config.squareSelectionHandles());
    m_saveLastRegion->setChecked(config.saveLastRegion());
    m_saveLastRegionOnCancel->setChecked(config.saveLastRegionOnCancel());
    m_saveLastRegionOnCancel->setEnabled(config.saveLastRegion());
#if defined(Q_OS_WIN)
    m_openWithDefaultApp->setText(config.openWithDefaultApp());
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    m_instantCaptureUseLastRegion->setChecked(
      config.instantCaptureUseLastRegion());
    m_instantCaptureSave->setChecked(config.instantCaptureSave());
#endif
    m_ignoreWholeScreenLastRegion->setChecked(
      config.ignoreWholeScreenLastRegion());
    m_ignoreWholeScreenLastRegion->setEnabled(config.saveLastRegion());
    m_reverseArrow->setChecked(config.reverseArrow());
    m_drawTextShadow->setChecked(config.drawTextShadow());
    m_drawCircleCounterOutline->setChecked(config.drawCircleCounterOutline());
    m_autoCloseIdleDaemon->setChecked(config.autoCloseIdleDaemon());
    m_predefinedColorPaletteLarge->setChecked(
      config.predefinedColorPaletteLarge());
    m_showStartupLaunchMessage->setChecked(config.showStartupLaunchMessage());
    m_showQuitPrompt->setChecked(config.showQuitPrompt());
    m_screenshotPathFixedCheck->setChecked(config.savePathFixed());
    m_undoLimit->setValue(config.undoLimit());
    m_arrowMoveStep->setValue(config.arrowMoveStep());
    m_arrowResizeStep->setValue(config.arrowResizeStep());
    m_xywhTimeout->setValue(
      config.value(QStringLiteral("showSelectionGeometryHideTime")).toInt());
    m_jpegQuality->setValue(config.jpegQuality());
    m_insecurePixelate->setChecked(config.insecurePixelate());
    const int geoPos = m_selectGeometryLocation->findData(
      config.value(QStringLiteral("showSelectionGeometry")).toInt());
    if (geoPos >= 0) {
        m_selectGeometryLocation->setCurrentIndex(geoPos);
    }
    m_setSaveAsFileExtension->setCurrentIndex(
      m_setSaveAsFileExtension->findText(config.saveAsFileExtension()));
#ifdef ENABLE_IMGUR
    m_uploadClientKey->setText(config.uploadClientSecret());
#endif

    if (allowEmptySavePath || !config.savePath().isEmpty()) {
        m_savePath->setText(config.savePath());
    }

    m_showTray->setChecked(!config.disabledTrayIcon());

#if !defined(Q_OS_MACOS)
    m_captureActiveMonitor->setChecked(config.captureActiveMonitor());
#endif
#if defined(Q_OS_MACOS)
    m_useNativeFullscreen->setChecked(config.useNativeFullscreen());
#endif
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    m_useX11LegacyScreenshot->setChecked(config.useX11LegacyScreenshot());
#endif
}

void GeneralConf::updateComponents()
{
    _updateComponents(false);
}

void GeneralConf::saveLastRegion(bool checked)
{
    ConfigHandler().setSaveLastRegion(checked);
    m_saveLastRegionOnCancel->setEnabled(checked);
    m_ignoreWholeScreenLastRegion->setEnabled(checked);
}

void GeneralConf::saveLastRegionOnCancel(bool checked)
{
    ConfigHandler().setSaveLastRegionOnCancel(checked);
}

#if defined(Q_OS_WIN)
void GeneralConf::openWithDefaultAppEdited()
{
    ConfigHandler().setOpenWithDefaultApp(
      m_openWithDefaultApp->text().trimmed());
}
#endif

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
void GeneralConf::instantCaptureUseLastRegion(bool checked)
{
    ConfigHandler().setInstantCaptureUseLastRegion(checked);
}

void GeneralConf::instantCaptureSave(bool checked)
{
    ConfigHandler().setInstantCaptureSave(checked);
}
#endif

void GeneralConf::ignoreWholeScreenLastRegion(bool checked)
{
    ConfigHandler().setIgnoreWholeScreenLastRegion(checked);
}

void GeneralConf::showHelpChanged(bool checked)
{
    ConfigHandler().setShowHelp(checked);
}

void GeneralConf::showSidePanelButtonChanged(bool checked)
{
    ConfigHandler().setShowSidePanelButton(checked);
}

void GeneralConf::showDesktopNotificationChanged(bool checked)
{
    ConfigHandler().setShowDesktopNotification(checked);
}

void GeneralConf::showAbortNotificationChanged(bool checked)
{
    ConfigHandler().setShowAbortNotification(checked);
}

#if !defined(DISABLE_UPDATE_CHECKER)
void GeneralConf::checkForUpdatesChanged(bool checked)
{
    ConfigHandler().setCheckForUpdates(checked);
}
#endif

void GeneralConf::allowMultipleGuiInstancesChanged(bool checked)
{
    ConfigHandler().setAllowMultipleGuiInstances(checked);
}

void GeneralConf::autoCloseIdleDaemonChanged(bool checked)
{
    ConfigHandler().setAutoCloseIdleDaemon(checked);
}

void GeneralConf::autostartChanged(bool checked)
{
    ConfigHandler().setStartupLaunch(checked);
}

void GeneralConf::importConfiguration()
{
    QString fileName = QFileDialog::getOpenFileName(this, tr("Import"));
    if (fileName.isEmpty()) {
        return;
    }
    const QString configPath = ConfigHandler().configFilePath();
    if (QFileInfo(fileName).canonicalFilePath() ==
        QFileInfo(configPath).canonicalFilePath()) {
        return;
    }
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly)) {
        QMessageBox::about(this, tr("Error"), tr("Unable to read file."));
        return;
    }
    constexpr qint64 kMaxConfigBytes = 1024 * 1024;
    const QByteArray raw = file.read(kMaxConfigBytes + 1);
    file.close();
    if (raw.size() > kMaxConfigBytes) {
        QMessageBox::about(
          this, tr("Error"), tr("Configuration file is too large."));
        return;
    }

    // Audit: validate the exact bytes that will be committed, not the
    // path. Re-opening fileName for validation while writing the earlier
    // `raw` snapshot let a concurrent edit slip unvalidated content into
    // the live config (TOCTOU). Validate a temp copy of the snapshot.
    QTemporaryFile candidateFile;
    candidateFile.setAutoRemove(true);
    if (!candidateFile.open() || candidateFile.write(raw) != raw.size() ||
        !candidateFile.flush()) {
        QMessageBox::about(this, tr("Error"), tr("Unable to read file."));
        return;
    }
    const QString candidatePath = candidateFile.fileName();
    QSettings candidate(candidatePath, QSettings::IniFormat);
    if (candidate.status() != QSettings::NoError) {
        QMessageBox::about(
          this, tr("Error"), tr("Selected file is not a valid configuration."));
        return;
    }
    // Audit R3: parseability alone is not enough -- a syntactically valid
    // file with semantically bad values (bad colors, out-of-range ints,
    // unknown keys) would become the live config and brick the next
    // capture behind the modal resolver. Validate the candidate with the
    // same checks the live config runs before committing it.
    if (!ConfigHandler::isValidConfigFile(candidatePath)) {
        QMessageBox::about(
          this,
          tr("Error"),
          tr("Selected configuration contains invalid settings and "
             "was not imported."));
        return;
    }

    QSaveFile config(configPath);
    if (!config.open(QFile::WriteOnly) || config.write(raw) != raw.size() ||
        !config.commit()) {
        config.cancelWriting();
        QMessageBox::about(this, tr("Error"), tr("Unable to write file."));
        return;
    }
}

void GeneralConf::exportFileConfiguration()
{
    const QString sourcePath = ConfigHandler().configFilePath();
    QString fileName =
      QFileDialog::getSaveFileName(this, tr("Save File"), sourcePath);

    // Cancel button or target same as source
    if (fileName.isEmpty() || QFileInfo(fileName).canonicalFilePath() ==
                                QFileInfo(sourcePath).canonicalFilePath()) {
        return;
    }

    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QFile::ReadOnly)) {
        QMessageBox::about(this, tr("Error"), tr("Unable to read file."));
        return;
    }
    // Audit: bound the export read like import does (1 MiB). A huge or
    // corrupt hand-placed config must not be slurped fully into memory.
    constexpr qint64 kMaxConfigBytes = 1024 * 1024;
    QByteArray raw;
    bool tooLarge = false;
    while (!sourceFile.atEnd()) {
        const qint64 remaining = kMaxConfigBytes + 1 - raw.size();
        if (remaining <= 0) {
            tooLarge = true;
            break;
        }
        const QByteArray chunk =
          sourceFile.read(qMin(remaining, qint64(65536)));
        if (chunk.isEmpty()) {
            break;
        }
        raw.append(chunk);
    }
    const bool readFailed = sourceFile.error() != QFile::NoError;
    sourceFile.close();
    if (tooLarge || raw.size() > kMaxConfigBytes) {
        QMessageBox::about(
          this, tr("Error"), tr("Configuration file is too large."));
        return;
    }
    if (readFailed) {
        QMessageBox::about(this, tr("Error"), tr("Unable to read file."));
        return;
    }

    QSaveFile targetFile(fileName);
    if (!targetFile.open(QFile::WriteOnly) ||
        targetFile.write(raw) != raw.size() || !targetFile.commit()) {
        targetFile.cancelWriting();
        QMessageBox::about(this, tr("Error"), tr("Unable to write file."));
    }
}

void GeneralConf::resetConfiguration()
{
    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(
      this,
      tr("Confirm Reset"),
      tr("Are you sure you want to reset the configuration?"),
      QMessageBox::Yes | QMessageBox::No);
    if (reply == QMessageBox::Yes) {
        m_savePath->setText(
          QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        ConfigHandler().setDefaultSettings();
        _updateComponents(true);
    }
}

void GeneralConf::initScrollArea()
{
    m_scrollArea = new QScrollArea(this);
    m_layout->addWidget(m_scrollArea);

    auto* content = new QWidget(m_scrollArea);
    m_scrollArea->setWidget(content);
    m_scrollArea->setWidgetResizable(true);
    // Let the list grow with the configuration window; a Maximum vertical
    // policy keeps the content at its size hint and leaves empty space when
    // the window is stretched.
    m_scrollArea->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    content->setObjectName("content");
    m_scrollArea->setObjectName("scrollArea");
    m_scrollArea->setStyleSheet(
      "#content, #scrollArea { background: transparent; border: 0px; }");
    m_scrollAreaLayout = new QVBoxLayout(content);
    m_scrollAreaLayout->setContentsMargins(0, 0, 20, 0);
}

void GeneralConf::initShowHelp()
{
    m_helpMessage = new QCheckBox(tr("Show help message"), this);
    m_helpMessage->setToolTip(tr("Show the help message at the beginning "
                                 "in the capture mode"));
    m_scrollAreaLayout->addWidget(m_helpMessage);

    connect(
      m_helpMessage, &QCheckBox::clicked, this, &GeneralConf::showHelpChanged);
}

void GeneralConf::initSaveLastRegion()
{
    m_saveLastRegion = new QCheckBox(tr("Use last region for GUI mode"), this);
    m_saveLastRegion->setToolTip(
      tr("Use the last region as the default selection for the next screenshot "
         "in GUI mode"));
    m_scrollAreaLayout->addWidget(m_saveLastRegion);

    connect(m_saveLastRegion,
            &QCheckBox::clicked,
            this,
            &GeneralConf::saveLastRegion);

    m_saveLastRegionOnCancel = new QCheckBox(
      tr("Also remember the region when the capture is cancelled"), this);
    m_saveLastRegionOnCancel->setToolTip(
      tr("Keep the selected region for the next capture even when the current "
         "capture is dismissed without saving"));
    m_scrollAreaLayout->addWidget(m_saveLastRegionOnCancel);

    connect(m_saveLastRegionOnCancel,
            &QCheckBox::clicked,
            this,
            &GeneralConf::saveLastRegionOnCancel);

    m_ignoreWholeScreenLastRegion = new QCheckBox(
      tr("Ignore last region when it covers the whole screen"), this);
    m_ignoreWholeScreenLastRegion->setToolTip(
      tr("Start with no selection if the last region was the entire screen, "
         "so a new region can be drawn right away"));
    m_scrollAreaLayout->addWidget(m_ignoreWholeScreenLastRegion);

    connect(m_ignoreWholeScreenLastRegion,
            &QCheckBox::clicked,
            this,
            &GeneralConf::ignoreWholeScreenLastRegion);
}

#if defined(Q_OS_WIN)
void GeneralConf::initOpenWithDefaultApp()
{
    auto* box = new QGroupBox(tr("Open With"), this);
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* layout = new QVBoxLayout(box);
    auto* hint = new QLabel(
      tr("Default application for Open With. Leave empty to use the Windows "
         "picker. Use % for the screenshot path."),
      box);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_openWithDefaultApp = new QLineEdit(box);
    m_openWithDefaultApp->setPlaceholderText(
      tr("e.g. C:\\Program Files\\App\\app.exe %"));
    layout->addWidget(m_openWithDefaultApp);

    connect(m_openWithDefaultApp,
            &QLineEdit::editingFinished,
            this,
            &GeneralConf::openWithDefaultAppEdited);
}
#endif

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
void GeneralConf::initInstantCapture()
{
    auto* box = new QGroupBox(tr("Instant capture (no overlay)"), this);
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* layout = new QVBoxLayout(box);
    auto* hint = new QLabel(
      tr("Assign a global shortcut named \"Instant capture (no overlay)\" in "
         "the Shortcuts tab. The capture is copied immediately."),
      box);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_instantCaptureUseLastRegion =
      new QCheckBox(tr("Use the last region instead of the full desktop"), box);
    layout->addWidget(m_instantCaptureUseLastRegion);
    connect(m_instantCaptureUseLastRegion,
            &QCheckBox::clicked,
            this,
            &GeneralConf::instantCaptureUseLastRegion);

    m_instantCaptureSave = new QCheckBox(tr("Also save instant captures"), box);
    layout->addWidget(m_instantCaptureSave);
    connect(m_instantCaptureSave,
            &QCheckBox::clicked,
            this,
            &GeneralConf::instantCaptureSave);
}
#endif

void GeneralConf::initShowSidePanelButton()
{
    m_sidePanelButton = new QCheckBox(tr("Show the side panel button"), this);
    m_sidePanelButton->setToolTip(
      tr("Show the side panel toggle button in the capture mode"));
    m_scrollAreaLayout->addWidget(m_sidePanelButton);

    connect(m_sidePanelButton,
            &QCheckBox::clicked,
            this,
            &GeneralConf::showSidePanelButtonChanged);
}

void GeneralConf::initShowDesktopNotification()
{
    m_sysNotifications = new QCheckBox(tr("Show desktop notifications"), this);
    m_sysNotifications->setToolTip(tr("Enable desktop notifications"));
    m_scrollAreaLayout->addWidget(m_sysNotifications);

    connect(m_sysNotifications,
            &QCheckBox::clicked,
            this,
            &GeneralConf::showDesktopNotificationChanged);
}

void GeneralConf::initShowAbortNotification()
{
    m_abortNotifications = new QCheckBox(tr("Show abort notifications"), this);
    m_abortNotifications->setToolTip(tr("Enable abort notifications"));
    m_scrollAreaLayout->addWidget(m_abortNotifications);

    connect(m_abortNotifications,
            &QCheckBox::clicked,
            this,
            &GeneralConf::showAbortNotificationChanged);
}

void GeneralConf::initShowTrayIcon()
{
    m_showTray = new QCheckBox(tr("Show tray icon"), this);
    m_showTray->setToolTip(tr("Show icon in the system tray"));
    m_scrollAreaLayout->addWidget(m_showTray);

    connect(m_showTray, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setDisabledTrayIcon(!checked);
    });
}

void GeneralConf::initHistoryConfirmationToDelete()
{
    m_historyConfirmationToDelete = new QCheckBox(
      tr("Confirmation required to delete screenshot from the latest uploads"),
      this);
    m_historyConfirmationToDelete->setToolTip(
      tr("Ask for confirmation to delete screenshot from the latest uploads"));
    m_scrollAreaLayout->addWidget(m_historyConfirmationToDelete);

    connect(m_historyConfirmationToDelete,
            &QCheckBox::clicked,
            this,
            &GeneralConf::historyConfirmationToDelete);
}

void GeneralConf::initConfigButtons()
{
    auto* buttonLayout = new QHBoxLayout();
    auto* box = new QGroupBox(tr("Configuration File"));
    box->setFlat(true);
    box->setLayout(buttonLayout);
    m_layout->addWidget(box);

    m_exportButton = new QPushButton(tr("Export"));
    buttonLayout->addWidget(m_exportButton);
    connect(m_exportButton,
            &QPushButton::clicked,
            this,
            &GeneralConf::exportFileConfiguration);

    m_importButton = new QPushButton(tr("Import"));
    buttonLayout->addWidget(m_importButton);
    connect(m_importButton,
            &QPushButton::clicked,
            this,
            &GeneralConf::importConfiguration);

    m_resetButton = new QPushButton(tr("Reset"));
    buttonLayout->addWidget(m_resetButton);
    connect(m_resetButton,
            &QPushButton::clicked,
            this,
            &GeneralConf::resetConfiguration);
}

#if !defined(DISABLE_UPDATE_CHECKER)
void GeneralConf::initCheckForUpdates()
{
    m_checkForUpdates = new QCheckBox(tr("Automatic check for updates"), this);
    m_checkForUpdates->setToolTip(tr("Check for updates automatically"));
    m_scrollAreaLayout->addWidget(m_checkForUpdates);

    connect(m_checkForUpdates,
            &QCheckBox::clicked,
            this,
            &GeneralConf::checkForUpdatesChanged);
}
#endif

void GeneralConf::initAllowMultipleGuiInstances()
{
    m_allowMultipleGuiInstances = new QCheckBox(
      tr("Allow multiple SlickShot GUI instances simultaneously"), this);
    m_allowMultipleGuiInstances->setToolTip(tr(
      "This allows you to take screenshots of SlickShot itself for example"));
    m_scrollAreaLayout->addWidget(m_allowMultipleGuiInstances);
    connect(m_allowMultipleGuiInstances,
            &QCheckBox::clicked,
            this,
            &GeneralConf::allowMultipleGuiInstancesChanged);
}

void GeneralConf::initAutoCloseIdleDaemon()
{
    m_autoCloseIdleDaemon = new QCheckBox(
      tr("Automatically unload from memory when it is not needed"), this);
    m_autoCloseIdleDaemon->setToolTip(tr(
      "Automatically close daemon (background process) when it is not needed"));
    m_scrollAreaLayout->addWidget(m_autoCloseIdleDaemon);
    connect(m_autoCloseIdleDaemon,
            &QCheckBox::clicked,
            this,
            &GeneralConf::autoCloseIdleDaemonChanged);
}

void GeneralConf::initAutostart()
{
    m_autostart = new QCheckBox(tr("Launch in background at startup"), this);
    m_autostart->setToolTip(tr(
      "Launch SlickShot daemon (background process) when computer is booted"));
    m_scrollAreaLayout->addWidget(m_autostart);

    connect(
      m_autostart, &QCheckBox::clicked, this, &GeneralConf::autostartChanged);
}

void GeneralConf::initShowStartupLaunchMessage()
{
    m_showStartupLaunchMessage =
      new QCheckBox(tr("Show welcome message on launch"), this);
    ConfigHandler config;
    m_showStartupLaunchMessage->setToolTip(
      tr("Show the welcome message box in the middle of the screen while "
         "taking a screenshot"));
    m_scrollAreaLayout->addWidget(m_showStartupLaunchMessage);

    connect(
      m_showStartupLaunchMessage, &QCheckBox::clicked, this, [](bool checked) {
          ConfigHandler().setShowStartupLaunchMessage(checked);
      });
}

void GeneralConf::initShowQuitPrompt()
{
    m_showQuitPrompt = new QCheckBox(tr("Ask before quit capture"), this);
    ConfigHandler config;
    m_showQuitPrompt->setToolTip(
      tr("Show the confirmation prompt before ESC quit"));
    m_scrollAreaLayout->addWidget(m_showQuitPrompt);

    connect(m_showQuitPrompt, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setShowQuitPrompt(checked);
    });
}

void GeneralConf::initPredefinedColorPaletteLarge()
{
    m_predefinedColorPaletteLarge =
      new QCheckBox(tr("Use large predefined color palette"), this);
    m_predefinedColorPaletteLarge->setToolTip(
      tr("Use a large predefined color palette"));
    m_scrollAreaLayout->addWidget(m_predefinedColorPaletteLarge);

    connect(m_predefinedColorPaletteLarge,
            &QCheckBox::clicked,
            this,
            [](bool checked) {
                ConfigHandler().setPredefinedColorPaletteLarge(checked);
            });
}
void GeneralConf::initCopyOnDoubleClick()
{
    m_copyOnDoubleClick = new QCheckBox(tr("Copy on double click"), this);
    m_copyOnDoubleClick->setToolTip(
      tr("Enable Copy to clipboard on Double Click"));
    m_scrollAreaLayout->addWidget(m_copyOnDoubleClick);

    connect(m_copyOnDoubleClick, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setCopyOnDoubleClick(checked);
    });
}

void GeneralConf::initCopyAndCloseAfterUpload()
{
    m_copyURLAfterUpload = new QCheckBox(tr("Copy URL after upload"), this);
    m_copyURLAfterUpload->setToolTip(
      tr("Copy URL after uploading was successful"));
    m_scrollAreaLayout->addWidget(m_copyURLAfterUpload);

    connect(m_copyURLAfterUpload, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setCopyURLAfterUpload(checked);
    });
}

void GeneralConf::initSaveAfterCopy()
{
    m_saveAfterCopy = new QCheckBox(tr("Save image after copy"), this);
    m_saveAfterCopy->setToolTip(
      tr("After copying the screenshot, save it to a file as well"));
    m_scrollAreaLayout->addWidget(m_saveAfterCopy);
    connect(m_saveAfterCopy,
            &QCheckBox::clicked,
            this,
            &GeneralConf::saveAfterCopyChanged);

    auto* box = new QGroupBox(tr("Save Path"));
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* vboxLayout = new QVBoxLayout();
    box->setLayout(vboxLayout);

    auto* pathLayout = new QHBoxLayout();

    QString path = ConfigHandler().savePath();
    m_savePath = new QLineEdit(path, this);
    m_savePath->setDisabled(true);
    QString foreground = this->palette().windowText().color().name();
    m_savePath->setStyleSheet(QStringLiteral("color: %1").arg(foreground));
    pathLayout->addWidget(m_savePath);

    m_changeSaveButton = new QPushButton(tr("Change..."), this);
    pathLayout->addWidget(m_changeSaveButton);
    connect(m_changeSaveButton,
            &QPushButton::clicked,
            this,
            &GeneralConf::changeSavePath);

    m_screenshotPathFixedCheck =
      new QCheckBox(tr("Use fixed path for screenshots to save"), this);
    connect(m_screenshotPathFixedCheck,
            &QCheckBox::toggled,
            this,
            &GeneralConf::togglePathFixed);

    vboxLayout->addLayout(pathLayout);
    vboxLayout->addWidget(m_screenshotPathFixedCheck);

    auto* extensionLayout = new QHBoxLayout();

    extensionLayout->addWidget(
      new QLabel(tr("Preferred save file extension:")));
    m_setSaveAsFileExtension = new QComboBox(this);

    QStringList imageFormatList;
    for (const auto& mimeType : QImageWriter::supportedImageFormats())
        imageFormatList.append(mimeType);

    m_setSaveAsFileExtension->addItems(imageFormatList);

    int currentIndex =
      m_setSaveAsFileExtension->findText(ConfigHandler().saveAsFileExtension());
    m_setSaveAsFileExtension->setCurrentIndex(currentIndex);

    connect(m_setSaveAsFileExtension,
            &QComboBox::currentTextChanged,
            this,
            &GeneralConf::setSaveAsFileExtension);

    extensionLayout->addWidget(m_setSaveAsFileExtension);
    vboxLayout->addLayout(extensionLayout);
}

void GeneralConf::historyConfirmationToDelete(bool checked)
{
    ConfigHandler().setHistoryConfirmationToDelete(checked);
}

void GeneralConf::initUploadHistoryMax()
{
    auto* box = new QGroupBox(tr("Latest Uploads Max Size"));
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* vboxLayout = new QVBoxLayout();
    box->setLayout(vboxLayout);

    m_uploadHistoryMax = new QSpinBox(this);
    m_uploadHistoryMax->setMaximum(50);
    QString foreground = this->palette().windowText().color().name();
    m_uploadHistoryMax->setStyleSheet(
      QStringLiteral("color: %1").arg(foreground));

    connect(m_uploadHistoryMax,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::uploadHistoryMaxChanged);
    vboxLayout->addWidget(m_uploadHistoryMax);
}

void GeneralConf::initUploadClientSecret()
{
    auto* box = new QGroupBox(tr("Imgur Application Client ID"));
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* vboxLayout = new QVBoxLayout();
    box->setLayout(vboxLayout);

    m_uploadClientKey = new QLineEdit(this);
    QString foreground = this->palette().windowText().color().name();
    m_uploadClientKey->setStyleSheet(
      QStringLiteral("color: %1").arg(foreground));
    m_uploadClientKey->setText(ConfigHandler().uploadClientSecret());
    connect(m_uploadClientKey,
            &QLineEdit::editingFinished,
            this,
            &GeneralConf::uploadClientKeyEdited);
    vboxLayout->addWidget(m_uploadClientKey);
}

void GeneralConf::uploadClientKeyEdited()
{
    ConfigHandler().setUploadClientSecret(m_uploadClientKey->text());
}

void GeneralConf::uploadHistoryMaxChanged(int max)
{
    ConfigHandler().setUploadHistoryMax(max);
}

void GeneralConf::initUndoLimit()
{
    auto* box = new QGroupBox(tr("Undo limit"));
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* vboxLayout = new QVBoxLayout();
    box->setLayout(vboxLayout);

    m_undoLimit = new QSpinBox(this);
    m_undoLimit->setMinimum(1);
    m_undoLimit->setMaximum(999);
    QString foreground = this->palette().windowText().color().name();
    m_undoLimit->setStyleSheet(QStringLiteral("color: %1").arg(foreground));

    connect(m_undoLimit,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::undoLimit);

    vboxLayout->addWidget(m_undoLimit);
}

void GeneralConf::undoLimit(int limit)
{
    ConfigHandler().setUndoLimit(limit);
}

void GeneralConf::initUseJpgForClipboard()
{
    m_useJpgForClipboard =
      new QCheckBox(tr("Use JPG format for clipboard (PNG default)"), this);

#ifdef Q_OS_WIN
    ConfigHandler().setUseJpgForClipboard(false);
    m_useJpgForClipboard->setVisible(false);
#else
    m_useJpgForClipboard->setToolTip(
      tr("Use lossy JPG format for clipboard (lossless PNG default)"));
    connect(m_useJpgForClipboard,
            &QCheckBox::clicked,
            this,
            &GeneralConf::useJpgForClipboardChanged);
#endif

    m_scrollAreaLayout->addWidget(m_useJpgForClipboard);
}

void GeneralConf::saveAfterCopyChanged(bool checked)
{
    ConfigHandler().setSaveAfterCopy(checked);
}

void GeneralConf::changeSavePath()
{
    QString path = ConfigHandler().savePath();
    path = chooseFolder(path);
    if (!path.isEmpty()) {
        m_savePath->setText(path);
        ConfigHandler().setSavePath(path);
    }
}

void GeneralConf::initCopyPathAfterSave()
{
    m_copyPathAfterSave = new QCheckBox(tr("Copy file path after save"), this);
    m_copyPathAfterSave->setToolTip(tr("Copy the file path to clipboard after "
                                       "the file is saved"));
    m_scrollAreaLayout->addWidget(m_copyPathAfterSave);
    connect(m_copyPathAfterSave, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setCopyPathAfterSave(checked);
    });
}

void GeneralConf::initAntialiasingPinZoom()
{
    m_antialiasingPinZoom =
      new QCheckBox(tr("Anti-aliasing image when zoom the pinned image"), this);
    m_antialiasingPinZoom->setToolTip(
      tr("After zooming the pinned image, should the image get smoothened or "
         "stay pixelated"));
    m_scrollAreaLayout->addWidget(m_antialiasingPinZoom);
    connect(m_antialiasingPinZoom, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setAntialiasingPinZoom(checked);
    });
}

void GeneralConf::initPinShadow()
{
    m_pinShadow =
      new QCheckBox(tr("Show drop shadow around the pinned image"), this);
    m_pinShadow->setToolTip(
      tr("Show or hide the drop shadow around the pinned image"));
    m_scrollAreaLayout->addWidget(m_pinShadow);
    connect(m_pinShadow, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setPinShadow(checked);
    });
}

void GeneralConf::initUploadWithoutConfirmation()
{
    m_uploadWithoutConfirmation =
      new QCheckBox(tr("Upload image without confirmation"), this);
    m_uploadWithoutConfirmation->setToolTip(
      tr("Upload image without confirmation"));
    m_scrollAreaLayout->addWidget(m_uploadWithoutConfirmation);
    connect(
      m_uploadWithoutConfirmation, &QCheckBox::clicked, this, [](bool checked) {
          ConfigHandler().setUploadWithoutConfirmation(checked);
      });
}

QString GeneralConf::folderPickerStartDir(const QString& pathDefault)
{
    // Start at the configured path when there is one; only fall back to
    // Pictures when the caller has no configured directory to offer.
    return pathDefault.isEmpty() ? QStandardPaths::writableLocation(
                                     QStandardPaths::PicturesLocation)
                                 : pathDefault;
}

const QString GeneralConf::chooseFolder(const QString& pathDefault)
{
    const QString startDir = folderPickerStartDir(pathDefault);
    const QString path = QFileDialog::getExistingDirectory(
      this,
      tr("Choose a Folder"),
      startDir,
      QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (path.isEmpty()) {
        return path;
    }

    if (!QFileInfo(path).isWritable()) {
        QMessageBox::about(
          this, tr("Error"), tr("Unable to write to directory."));
        return QString();
    }

    return path;
}

void GeneralConf::initShowMagnifier()
{
    m_showMagnifier = new QCheckBox(tr("Show magnifier"), this);
    m_showMagnifier->setToolTip(tr("Enable a magnifier while selecting the "
                                   "screenshot area"));

    m_scrollAreaLayout->addWidget(m_showMagnifier);
    connect(m_showMagnifier, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setShowMagnifier(checked);
    });
}

void GeneralConf::initSquareMagnifier()
{
    m_squareMagnifier = new QCheckBox(tr("Square shaped magnifier"), this);
    m_squareMagnifier->setToolTip(tr("Make the magnifier to be square-shaped"));
    m_scrollAreaLayout->addWidget(m_squareMagnifier);
    connect(m_squareMagnifier, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setSquareMagnifier(checked);
    });
}

void GeneralConf::initShowCrosshairLines()
{
    m_showCrosshairLines =
      new QCheckBox(tr("Show cursor crosshair lines"), this);
    m_showCrosshairLines->setToolTip(
      tr("Draw full-screen horizontal and vertical alignment lines through the "
         "cursor while selecting"));
    m_scrollAreaLayout->addWidget(m_showCrosshairLines);
    connect(m_showCrosshairLines, &QCheckBox::clicked, this, [](bool checked) {
        ConfigHandler().setShowCrosshairLines(checked);
    });
}

void GeneralConf::initSquareSelectionHandles()
{
    m_squareSelectionHandles =
      new QCheckBox(tr("Square selection handles"), this);
    m_squareSelectionHandles->setToolTip(
      tr("Use square resize handles on the capture selection border"));
    m_scrollAreaLayout->addWidget(m_squareSelectionHandles);
    connect(
      m_squareSelectionHandles, &QCheckBox::clicked, this, [](bool checked) {
          ConfigHandler().setSquareSelectionHandles(checked);
      });
}

void GeneralConf::initShowSelectionGeometry()
{
    auto* tobox = new QHBoxLayout();

    int timeout =
      ConfigHandler().value("showSelectionGeometryHideTime").toInt();
    m_xywhTimeout = new QSpinBox();
    m_xywhTimeout->setRange(0, INT_MAX);
    m_xywhTimeout->setToolTip(
      tr("Milliseconds before geometry display hides; 0 means do not hide"));
    m_xywhTimeout->setValue(timeout);
    tobox->addWidget(m_xywhTimeout);
    tobox->addWidget(new QLabel(tr("Set geometry display timeout (ms)")));

    m_scrollAreaLayout->addLayout(tobox);
    connect(m_xywhTimeout,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::setSelGeoHideTime);

    auto* box = new QGroupBox(tr("Selection Geometry Display"));
    box->setFlat(true);
    m_layout->addWidget(box);

    auto* vboxLayout = new QVBoxLayout();
    box->setLayout(vboxLayout);
    auto* selGeoLayout = new QHBoxLayout();
    selGeoLayout->addWidget(new QLabel(tr("Display Location")));
    m_selectGeometryLocation = new QComboBox(this);

    m_selectGeometryLocation->addItem(tr("None"), GeneralConf::xywh_none);
    m_selectGeometryLocation->addItem(tr("Top Left"),
                                      GeneralConf::xywh_top_left);
    m_selectGeometryLocation->addItem(tr("Top Right"),
                                      GeneralConf::xywh_top_right);
    m_selectGeometryLocation->addItem(tr("Bottom Left"),
                                      GeneralConf::xywh_bottom_left);
    m_selectGeometryLocation->addItem(tr("Bottom Right"),
                                      GeneralConf::xywh_bottom_right);
    m_selectGeometryLocation->addItem(tr("Center"), GeneralConf::xywh_center);

    // pick up int from config and use findData
    int pos = ConfigHandler().value("showSelectionGeometry").toInt();
    m_selectGeometryLocation->setCurrentIndex(
      m_selectGeometryLocation->findData(pos));

    connect(
      m_selectGeometryLocation,
      static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
      this,
      &GeneralConf::setGeometryLocation);

    selGeoLayout->addWidget(m_selectGeometryLocation);
    vboxLayout->addLayout(selGeoLayout);
    vboxLayout->addStretch();
}

void GeneralConf::initJpegQuality()
{
    auto* tobox = new QHBoxLayout();

    int quality = ConfigHandler().value("jpegQuality").toInt();
    m_jpegQuality = new QSpinBox();
    m_jpegQuality->setRange(0, 100);
    m_jpegQuality->setToolTip(tr("Quality range of 0-100; Higher number is "
                                 "better quality and larger file size"));
    m_jpegQuality->setValue(quality);
    tobox->addWidget(m_jpegQuality);
    tobox->addWidget(new QLabel(tr("JPEG Quality")));

    m_scrollAreaLayout->addLayout(tobox);
    connect(m_jpegQuality,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::setJpegQuality);
}

void GeneralConf::initArrowMoveStep()
{
    auto* tobox = new QHBoxLayout();

    m_arrowMoveStep = new QSpinBox(this);
    m_arrowMoveStep->setRange(1, 200);
    m_arrowMoveStep->setToolTip(
      tr("Pixels to move the selection per arrow key press"));
    tobox->addWidget(m_arrowMoveStep);
    tobox->addWidget(new QLabel(tr("Arrow move step (px)")));

    m_scrollAreaLayout->addLayout(tobox);
    connect(m_arrowMoveStep,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::setArrowMoveStep);
}

void GeneralConf::initArrowResizeStep()
{
    auto* tobox = new QHBoxLayout();

    m_arrowResizeStep = new QSpinBox(this);
    m_arrowResizeStep->setRange(1, 200);
    m_arrowResizeStep->setToolTip(
      tr("Pixels to resize the selection per Shift+arrow key press"));
    tobox->addWidget(m_arrowResizeStep);
    tobox->addWidget(new QLabel(tr("Arrow resize step (px)")));

    m_scrollAreaLayout->addLayout(tobox);
    connect(m_arrowResizeStep,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &GeneralConf::setArrowResizeStep);
}

void GeneralConf::initReverseArrow()
{
    m_reverseArrow = new QCheckBox(tr("Reverse arrow"), this);
    m_reverseArrow->setToolTip(tr("Draw the arrow head first"));
    m_scrollAreaLayout->addWidget(m_reverseArrow);

    connect(
      m_reverseArrow, &QCheckBox::clicked, this, &GeneralConf::setReverseArrow);
}

void GeneralConf::initDrawCircleCounterOutline()
{
    m_drawCircleCounterOutline =
      new QCheckBox(tr("Draw outline around circle counter"), this);
    m_drawCircleCounterOutline->setToolTip(
      tr("Draw a contrasting ring around the counter bubble so it stays "
         "visible on any background"));
    m_scrollAreaLayout->addWidget(m_drawCircleCounterOutline);

    connect(
      m_drawCircleCounterOutline, &QCheckBox::clicked, this, [](bool checked) {
          ConfigHandler().setDrawCircleCounterOutline(checked);
      });
}

void GeneralConf::initInsecurePixelate()
{
    m_insecurePixelate = new QCheckBox(tr("Insecure Pixelate"), this);
    m_insecurePixelate->setToolTip(
      tr("Draw the pixelation effect in an insecure but more asethetic way."));
    m_insecurePixelate->setChecked(ConfigHandler().insecurePixelate());
    m_scrollAreaLayout->addWidget(m_insecurePixelate);

    connect(m_insecurePixelate,
            &QCheckBox::clicked,
            this,
            &GeneralConf::setInsecurePixelate);
}

void GeneralConf::setSelGeoHideTime(int v)
{
    ConfigHandler().setValue("showSelectionGeometryHideTime", v);
}

void GeneralConf::setJpegQuality(int v)
{
    ConfigHandler().setJpegQuality(v);
}

void GeneralConf::setArrowMoveStep(int v)
{
    ConfigHandler().setArrowMoveStep(v);
}

void GeneralConf::setArrowResizeStep(int v)
{
    ConfigHandler().setArrowResizeStep(v);
}

void GeneralConf::setGeometryLocation(int index)
{
    ConfigHandler().setValue("showSelectionGeometry",
                             m_selectGeometryLocation->itemData(index));
}

void GeneralConf::togglePathFixed()
{
    ConfigHandler().setSavePathFixed(m_screenshotPathFixedCheck->isChecked());
}

void GeneralConf::setSaveAsFileExtension(const QString& extension)
{
    ConfigHandler().setSaveAsFileExtension(extension);
}

void GeneralConf::useJpgForClipboardChanged(bool checked)
{
    ConfigHandler().setUseJpgForClipboard(checked);
}

void GeneralConf::setReverseArrow(bool checked)
{
    ConfigHandler().setReverseArrow(checked);
}

void GeneralConf::setInsecurePixelate(bool checked)
{
    ConfigHandler().setInsecurePixelate(checked);
}

void GeneralConf::initDrawTextShadow()
{
    m_drawTextShadow = new QCheckBox(tr("Text tool shadow"), this);
    m_drawTextShadow->setToolTip(
      tr("Draw a shadow under text to improve readability against contrasting "
         "backgrounds."));
    m_drawTextShadow->setChecked(ConfigHandler().drawTextShadow());
    m_scrollAreaLayout->addWidget(m_drawTextShadow);

    connect(m_drawTextShadow,
            &QCheckBox::clicked,
            this,
            &GeneralConf::setDrawTextShadow);
}

void GeneralConf::setDrawTextShadow(bool checked)
{
    ConfigHandler().setDrawTextShadow(checked);
}

#if !defined(Q_OS_MACOS)
void GeneralConf::initCaptureActiveMonitor()
{
    m_captureActiveMonitor = new QCheckBox(
      tr("Capture active monitor in X11 and Windows (skip monitor selection)"),
      this);
    m_captureActiveMonitor->setToolTip(
      tr("Automatically capture the monitor where the cursor is located "
         "instead of showing the monitor selection dialog. "
         "This feature is not supported on macOS and Wayland."));
    m_scrollAreaLayout->addWidget(m_captureActiveMonitor);

    connect(m_captureActiveMonitor,
            &QCheckBox::clicked,
            this,
            &GeneralConf::captureActiveMonitorChanged);
}

void GeneralConf::captureActiveMonitorChanged(bool checked)
{
    ConfigHandler().setCaptureActiveMonitor(checked);
}
#endif

#if defined(Q_OS_MACOS)
void GeneralConf::initUseNativeFullscreen()
{
    m_useNativeFullscreen =
      new QCheckBox(tr("Use native fullscreen for capture overlay"), this);
    m_useNativeFullscreen->setToolTip(
      tr("Use macOS native fullscreen mode for the capture overlay. "
         "When disabled (default), the overlay avoids the fullscreen "
         "desktop animation."));
    m_scrollAreaLayout->addWidget(m_useNativeFullscreen);

    connect(m_useNativeFullscreen,
            &QCheckBox::clicked,
            this,
            &GeneralConf::useNativeFullscreenChanged);
}

void GeneralConf::useNativeFullscreenChanged(bool checked)
{
    ConfigHandler().setUseNativeFullscreen(checked);
}
#endif

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
void GeneralConf::initUseX11LegacyScreenshot()
{
    m_useX11LegacyScreenshot =
      new QCheckBox(tr("Use legacy X11 screenshot method"), this);
    m_useX11LegacyScreenshot->setToolTip(
      tr("Bypass the freedesktop portal and use Qt's native X11 screen "
         "capture. Enable this if your window manager lacks "
         "xdg-desktop-portal (e.g. xmonad, i3). "
         "Only effective on X11; ignored on Wayland."));
    m_scrollAreaLayout->addWidget(m_useX11LegacyScreenshot);

    connect(m_useX11LegacyScreenshot,
            &QCheckBox::clicked,
            this,
            &GeneralConf::useX11LegacyScreenshotChanged);
}

void GeneralConf::useX11LegacyScreenshotChanged(bool checked)
{
    ConfigHandler().setUseX11LegacyScreenshot(checked);
}
#endif
