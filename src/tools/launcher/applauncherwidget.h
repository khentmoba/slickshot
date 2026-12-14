// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

// Must be included before #if def, otherwise Q_OS_WIN is unknown
#include <QSysInfo>

#if defined(Q_OS_WIN)
#include "utils/winlnkfileparse.h"
#else
#include "utils/desktopfileparse.h"
#endif

#include <QMap>
#include <QTemporaryFile>
#include <QWidget>

class QTabWidget;
class QCheckBox;
class QVBoxLayout;
class QLineEdit;
class QListWidget;

class AppLauncherWidget : public QWidget
{
    Q_OBJECT
public:
    explicit AppLauncherWidget(const QPixmap& p, QWidget* parent = nullptr);
    ~AppLauncherWidget() override;
    static void scheduleTempFileRemoval(const QString& path, int delayMs);

private slots:
    void launch(const QModelIndex& index);
    void checkboxClicked(const bool enabled);
    void searchChanged(const QString& text);

private:
    void removeTempFile();
    void releaseTempFile();
    void initListWidget();
    void initAppMap();
    void configureListView(QListWidget* widget);
    void addAppsToListWidget(QListWidget* widget,
                             const QVector<DesktopAppData>& appList);
    void keyPressEvent(QKeyEvent* keyEvent) override;

#if defined(Q_OS_WIN)
    WinLnkFileParser m_parser;
#else
    // Audit (P2): category-grouped result of the worker-thread .desktop
    // scan (icons resolved on delivery). m_scanLanded distinguishes
    // "scan has not landed yet" from "scan landed, found nothing"
    // (review D6 -- a plain is-empty check conflated the two).
    QMap<QString, QVector<DesktopAppData>> m_parserApps;
    bool m_scanLanded = false;
#endif
    // Audit P2: Start Menu scan result. Populated on a worker thread and
    // delivered by signal; search/list contents arrive after the window
    // is already shown instead of freezing the capture UI.
    QMap<QString, QVector<DesktopAppData>> m_appsMap;
    QPixmap m_pixmap;
    QTemporaryFile* m_tempFile = nullptr;
    bool m_keepOpen;
    // Audit P2: nullptr until the constructor creates it; the scan-finished
    // handler checks before touching it.
    QCheckBox* m_keepOpenCheckbox = nullptr;
    QCheckBox* m_terminalCheckbox;
    QVBoxLayout* m_layout;
    QLineEdit* m_lineEdit;
    QListWidget* m_filterList;
    QTabWidget* m_tabWidget;
};
