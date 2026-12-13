// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2018 Alejandro Sirgo Rica & Contributors

#include "capturelauncher.h"
#include "./ui_capturelauncher.h"
#include "config/cacheutils.h"
#include "core/flameshot.h"
#include "core/qguiappcurrentscreen.h"
#include "utils/globalvalues.h"
#include "utils/screenshotsaver.h"

#include <QGuiApplication>
#include <QMessageBox>
#include <QMimeData>
#include <QScreen>

// https://github.com/KDE/spectacle/blob/941c1a517be82bed25d1254ebd735c29b0d2951c/src/Gui/KSWidget.cpp
// https://github.com/KDE/spectacle/blob/941c1a517be82bed25d1254ebd735c29b0d2951c/src/Gui/KSMainWindow.cpp

CaptureLauncher::CaptureLauncher(QDialog* parent)
  : QDialog(parent)
  , ui(new Ui::CaptureLauncher)
  , m_countdownTimer(new QTimer(this))
  , m_captureWatchdog(new QTimer(this))
  , m_remainingSeconds(0)
{
    ui->setupUi(this);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon(GlobalValues::iconPath()));
    bool ok;

    ui->captureType->insertItem(
      1, tr("Rectangular Region"), CaptureRequest::GRAPHICAL_MODE);

#if defined(Q_OS_MACOS)
    // Following to MacOS philosophy (one application cannot be displayed on
    // more than one display)
    ui->captureType->insertItem(
      2, tr("Full Screen (Current Display)"), CaptureRequest::FULLSCREEN_MODE);
#else
    ui->captureType->insertItem(
      2, tr("Full Screen"), CaptureRequest::FULLSCREEN_MODE);
    const QList<QScreen*> screens = QGuiApplication::screens();
    for (int i = 0; i < screens.size(); ++i) {
        QScreen* screen = screens[i];
        QRect geom = screen->geometry();
        QString monitorText = tr("Monitor %1: %2 (%3x%4)")
                                .arg(i + 1)
                                .arg(screen->name())
                                .arg(geom.width())
                                .arg(geom.height());
        ui->monitorSelection->addItem(monitorText, i);
    }
    // Select current screen by default
    QScreen* currentScreen = QGuiAppCurrentScreen().currentScreen();
    int currentIndex = screens.indexOf(currentScreen);
    if (currentIndex >= 0) {
        ui->monitorSelection->setCurrentIndex(currentIndex);
    }
#endif

#ifdef Q_OS_MACOS
    ui->monitorLabel->setVisible(false);
    ui->monitorSelection->setVisible(false);
#else
    if (screens.size() <= 1) {
        ui->monitorLabel->setVisible(false);
        ui->monitorSelection->setVisible(false);
    }
#endif

    ui->delayTime->setSpecialValueText(tr("No Delay"));
    ui->launchButton->setFocus();

    ui->countdownLabel->setVisible(false);
    ui->countdownLabel->setStyleSheet(
      "QLabel { font-size: 24px; font-weight: bold;}");
    ui->countdownLabel->setAlignment(Qt::AlignCenter);

    // Connect countdown timer
    connect(m_countdownTimer,
            &QTimer::timeout,
            this,
            &CaptureLauncher::updateCountdown);

    // Audit: if requestCapture() silent-returns (a capture is already in
    // flight), neither captureTaken nor captureFailed ever fires and the
    // Launch button would stay disabled forever. The watchdog re-enables
    // it and re-shows the window so the launcher can never wedge.
    // Audit D6: a slow but legitimate capture (user annotating for >30 s)
    // must not trip the watchdog -- re-arm while a capture is running and
    // only give up (recover the button) when no capture is in flight.
    m_captureWatchdog->setSingleShot(true);
    connect(m_captureWatchdog, &QTimer::timeout, this, [this]() {
        if (Flameshot::instance()->isCaptureInProgress()) {
            m_captureWatchdog->start(10000);
            return;
        }
        disconnectCaptureSlots();
        m_countdownTimer->stop();
        ui->countdownLabel->setVisible(false);
        show();
        ui->launchButton->setEnabled(true);
    });

    // Function to add or remove plural to seconds
    connect(ui->delayTime,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            [this](int val) {
                QString suffix = val == 1 ? tr(" second") : tr(" seconds");
                this->ui->delayTime->setSuffix(suffix);
            });

    connect(ui->launchButton,
            &QPushButton::clicked,
            this,
            &CaptureLauncher::startCapture);

    connect(ui->captureType,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this]() {
                auto mode = static_cast<CaptureRequest::CaptureMode>(
                  ui->captureType->currentData().toInt());
                if (mode == CaptureRequest::CaptureMode::GRAPHICAL_MODE) {
                    ui->sizeLabel->show();
                    ui->screenshotX->show();
                    ui->screenshotY->show();
                    ui->screenshotWidth->show();
                    ui->screenshotHeight->show();
                } else {
                    ui->sizeLabel->hide();
                    ui->screenshotX->hide();
                    ui->screenshotY->hide();
                    ui->screenshotWidth->hide();
                    ui->screenshotHeight->hide();
                }
            });

    loadLastRegion();
    // Keep the region inputs in sync with the last accepted selection, also
    // for captures started outside the launcher (tray icon, `flameshot gui`)
    connect(Flameshot::instance(),
            &Flameshot::captureTaken,
            this,
            &CaptureLauncher::loadLastRegion);

    ui->screenshotWidth->setMaximumWidth(70);
    ui->screenshotHeight->setMaximumWidth(70);
    ui->screenshotX->setMaximumWidth(70);
    ui->screenshotY->setMaximumWidth(70);
    adjustSize();
    show();
    // Call show() first, otherwise the correct geometry cannot be fetched
    // for centering the window on the screen
    if (QScreen* screen = QGuiAppCurrentScreen().currentScreen()) {
        QRect position = frameGeometry();
        position.moveCenter(screen->availableGeometry().center());
        move(position.topLeft());
    }
}

// HACK:
// https://github.com/KDE/spectacle/blob/fa1e780b8bf3df3ac36c410b9ece4ace041f401b/src/Gui/KSMainWindow.cpp#L70
void CaptureLauncher::startCapture()
{
    // Audit: never disable the button when a capture is already running --
    // requestCapture() would silent-return and no signal would ever
    // re-enable it.
    if (Flameshot::instance()->isCaptureInProgress()) {
        return;
    }

    auto const additionalDelayToHideUI = 600;
    auto const secondsToMilliseconds = 1000;
    auto mode = static_cast<CaptureRequest::CaptureMode>(
      ui->captureType->currentData().toInt());

    // Validate BEFORE disabling the button / starting the countdown /
    // hiding: a refusal here must leave the launcher fully usable. The
    // old order started the countdown timer first, so a refused region
    // still elapsed the countdown and hid the launcher with no capture.
    QRect initialSelection;
    if (mode == CaptureRequest::CaptureMode::GRAPHICAL_MODE) {
        bool okX = false, okY = false, okW = false, okH = false;
        const int x = ui->screenshotX->text().toInt(&okX);
        const int y = ui->screenshotY->text().toInt(&okY);
        const int w = ui->screenshotWidth->text().toInt(&okW);
        const int h = ui->screenshotHeight->text().toInt(&okH);
        // toInt() without the ok flag silently coerces cleared/non-numeric
        // fields to 0 and accepts negative sizes, producing an invisible
        // invalid selection whose export buttons no-op. Refuse instead.
        if (!okX || !okY || !okW || !okH || w < 1 || h < 1) {
            QMessageBox::warning(
              this,
              tr("Invalid region"),
              tr("Region X, Y, width and height must be whole numbers, "
                 "with width and height at least 1."));
            return;
        }
        initialSelection = QRect(x, y, w, h);
    }

    ui->launchButton->setEnabled(false);
    // Audit D4: clamp to the same 600 s bound CaptureRequest saturates at,
    // so the countdown, the request, and the watchdog always agree.
    const int delaySeconds = qBound(0, ui->delayTime->value(), 600);
    // Arm before dispatch: user delay + hide-UI delay + generous grace
    // for the overlay. Stopped by onCaptureTaken/onCaptureFailed.
    m_captureWatchdog->start(delaySeconds * 1000 + 600 + 30000);

    if (delaySeconds > 0) {
        m_remainingSeconds = delaySeconds;
        ui->countdownLabel->setVisible(true);
        ui->countdownLabel->setText(QString::number(m_remainingSeconds));
        m_countdownTimer->start(1000);
    } else {
        hide();
    }

    CaptureRequest req(
      mode, additionalDelayToHideUI + delaySeconds * secondsToMilliseconds);
    if (mode == CaptureRequest::CaptureMode::GRAPHICAL_MODE) {
        req.setInitialSelection(initialSelection);
    }

#ifndef Q_OS_MACOS
    bool monitorOk = false;
    int selectedMonitor = ui->monitorSelection->currentData().toInt(&monitorOk);
    // Audit: an empty/invalid combo data coerced to monitor 0 here; only
    // carry the selection when the combo actually provided one.
    if (monitorOk) {
        req.setSelectedMonitor(selectedMonitor);
    }
#else
    req.setSelectedMonitor(-1);
#endif

    connectCaptureSlots();
    Flameshot::instance()->requestCapture(req);
}

void CaptureLauncher::loadLastRegion()
{
    auto lastRegion = getLastRegion();
    ui->screenshotX->setText(QString::number(lastRegion.x()));
    ui->screenshotY->setText(QString::number(lastRegion.y()));
    ui->screenshotWidth->setText(QString::number(lastRegion.width()));
    ui->screenshotHeight->setText(QString::number(lastRegion.height()));
}

void CaptureLauncher::connectCaptureSlots() const
{
    connect(Flameshot::instance(),
            &Flameshot::captureTaken,
            this,
            &CaptureLauncher::onCaptureTaken);
    connect(Flameshot::instance(),
            &Flameshot::captureFailed,
            this,
            &CaptureLauncher::onCaptureFailed);
}

void CaptureLauncher::disconnectCaptureSlots() const
{
    // Hack for MacOS
    // for some strange reasons MacOS sends multiple "captureTaken" signals
    // (random number, usually from 1 up to 20).
    // So now it enables signal on "Capture new screenshot" button and disables
    // on first success of fail.
    disconnect(Flameshot::instance(),
               &Flameshot::captureTaken,
               this,
               &CaptureLauncher::onCaptureTaken);
    disconnect(Flameshot::instance(),
               &Flameshot::captureFailed,
               this,
               &CaptureLauncher::onCaptureFailed);
}

void CaptureLauncher::onCaptureTaken(QPixmap const& screenshot)
{
    // MacOS specific, more details in the function disconnectCaptureSlots()
    disconnectCaptureSlots();
    m_captureWatchdog->stop();
    m_countdownTimer->stop();
    ui->countdownLabel->setVisible(false);

    auto mode = static_cast<CaptureRequest::CaptureMode>(
      ui->captureType->currentData().toInt());

    if (mode == CaptureRequest::FULLSCREEN_MODE) {
        saveToFilesystemGUI(screenshot);
    }
    ui->launchButton->setEnabled(true);
}

void CaptureLauncher::onCaptureFailed()
{
    // MacOS specific, more details in the function disconnectCaptureSlots()
    disconnectCaptureSlots();
    m_captureWatchdog->stop();
    m_countdownTimer->stop();
    ui->countdownLabel->setVisible(false);
    show();
    ui->launchButton->setEnabled(true);
}

void CaptureLauncher::updateCountdown()
{
    m_remainingSeconds--;

    if (m_remainingSeconds > 0) {
        ui->countdownLabel->setText(QString::number(m_remainingSeconds));
    } else {
        m_countdownTimer->stop();
        ui->countdownLabel->setVisible(false);
        hide();
    }
}

CaptureLauncher::~CaptureLauncher()
{
    delete ui;
}
