// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "desktopfileparse.h"
#include <QFileInfo>
#include <QIcon>
#include <QMap>
#include <QStringList>

class QDir;
class QString;
class QThread;

struct CompareAppByName
{
    bool operator()(const DesktopAppData a, const DesktopAppData b)
    {
        return (a.name < b.name);
    }
};

namespace slickshot::openwith {

// Pure scan data produced off the GUI thread. Icons are extracted on the
// GUI thread afterwards (audit D2): shell-icon extraction creates
// pixmap-backed QIcons, which must happen on the thread with a GUI.
struct ScannedApp
{
    QString name;
    QString exec;
    QStringList categories;
};

} // namespace slickshot::openwith

// Worker QObject that owns the scan. It lives on the worker thread (moved
// there by startScanAsync()), so its slots genuinely run off the GUI
// thread -- connecting QThread::started with a GUI-owned context object
// would queue the slot back to the GUI thread (audit D2).
class WinLnkScanWorker : public QObject
{
    Q_OBJECT
public:
    explicit WinLnkScanWorker(QObject* parent = nullptr);

public slots:
    void runScan();

signals:
    // Delivered queued to the GUI thread (the receiver lives there).
    void scanFinished(const QVector<slickshot::openwith::ScannedApp>& apps);

private:
    // Audit: registry sweep moved here so it runs on the worker thread
    // (runScan), not in the constructor on the GUI thread.
    void loadGraphicAssociates();
    QStringList m_GraphicAppsList;
};

class WinLnkFileParser : public QObject
{
    Q_OBJECT
public:
    explicit WinLnkFileParser(QObject* parent = nullptr);
    ~WinLnkFileParser() override;
    DesktopAppData parseLnkFile(const QFileInfo& fiLnk, bool& ok) const;
    int processDirectory(const QDir& dir);
    static QString getAllUsersStartMenuPath();

    // Audit P2/D2: run the Start Menu walk on a worker thread (only the
    // walk + target resolution); emits scanFinished on completion so the
    // caller extracts icons and populates the UI on the GUI thread.
    void startScanAsync();
    QVector<DesktopAppData> getAppsByCategory(const QString& category);
    QMap<QString, QVector<DesktopAppData>> getAppsByCategory(
      const QStringList& categories);

signals:
    void scanFinished(const QVector<slickshot::openwith::ScannedApp>& apps);

private slots:
    void handleScanFinished(
      const QVector<slickshot::openwith::ScannedApp>& apps);

private:
    void getImageFileExtAssociates(const QStringList& sListImgExt);
    // Lazy: the OpenWithList registry enumeration runs on first
    // synchronous use, never in the ctor (the parser is an
    // AppLauncherWidget member constructed on the GUI thread on every
    // dialog open, including cache hits).
    void ensureGraphicAppsLoaded() const;

    QVector<DesktopAppData> m_appList;
    mutable QStringList m_GraphicAppsList;
    mutable bool m_graphicAppsLoaded = false;
    QThread* m_scanThread = nullptr;
    WinLnkScanWorker* m_scanWorker = nullptr;
};
