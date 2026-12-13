// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2018 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QDialog>
#include <QPointer>
#include <QTimer>

class QScreen;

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
    // Re-arm count for the current capture; reset in startCapture().
    // (A ctor-local captured by reference would dangle: review loop D1.)
    int m_watchdogRearms{ 0 };
    int m_remainingSeconds;
    void connectCaptureSlots() const;
    void disconnectCaptureSlots() const;
    void updateCountdown();
    // Rebuilds the monitor combo from the live QGuiApplication screens
    // (preserving the selection by screen identity). Called once at
    // construction and whenever a screen is added/removed, so a monitor
    // unplugged while the launcher is open cannot leave a stale index.
    void refreshMonitorCombo();
    // Validated monitor index for the current selection; -1 (cursor
    // monitor) when the stored index no longer exists.
    int validatedSelectedMonitor() const;
    // The user's explicit selection by identity (updated on combo
    // activation), resolved against the CURRENT screen list so a
    // reorder/removal cannot silently shift it to another monitor.
    QPointer<QScreen> m_selectedScreen;

private slots:
    void startCapture();
    void loadLastRegion();
    void onCaptureTaken(QPixmap const& p);
    void onCaptureFailed();
};
