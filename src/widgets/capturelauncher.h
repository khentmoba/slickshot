// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2018 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QDialog>
#include <QTimer>

QT_BEGIN_NAMESPACE
namespace Ui {
class CaptureLauncher;
}
QT_END_NAMESPACE

class CaptureLauncher : public QDialog
{
    Q_OBJECT

public:
    explicit CaptureLauncher(QDialog* parent = nullptr);
    ~CaptureLauncher();

private:
    Ui::CaptureLauncher* ui;
    QTimer* m_countdownTimer;
    // Audit: watchdog that re-enables the Launch button if a requested
    // capture never reports taken/failed (duplicate suppression in
    // Flameshot::requestCapture() silent-returns).
    QTimer* m_captureWatchdog{ nullptr };
    int m_remainingSeconds;
    void connectCaptureSlots() const;
    void disconnectCaptureSlots() const;
    void updateCountdown();

private slots:
    void startCapture();
    void loadLastRegion();
    void onCaptureTaken(QPixmap const& p);
    void onCaptureFailed();
};
