// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "utils/desktopinfo.h"

#include <QEvent>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QScreen>
#include <functional>

class QEventLoop;
class QWidget;
class MonitorPreview;

class ScreenGrabber : public QObject
{
    Q_OBJECT
public:
    explicit ScreenGrabber(QObject* parent = nullptr);
    enum class PortalStatus
    {
        Success,
        Unavailable,
        Failed
    };
    QPixmap grabEntireDesktop(bool& ok, int preSelectedMonitor = -1);
    QPixmap grabFullDesktop(bool& ok);
    QRect screenGeometry(QScreen* screen);
    QPixmap grabScreen(QScreen* screenNumber, bool& ok);
    PortalStatus freeDesktopPortal(QPixmap& res, QString& errorDetail);
    int getSelectedMonitor() const { return m_selectedMonitor; }
    QScreen* getSelectedScreen() const;
    QPixmap selectMonitorAndCrop(const QPixmap& fullScreenshot, bool& ok);

    static QList<QRect> computePhysicalScreenRects(
      const QList<QRect>& logicalGeoms,
      const QList<qreal>& dprs);

    // Composites per-screen pixmaps onto a canvas sized from physRects.
    // grab(i) returns monitor i's pixmap (or null on failure). A null from
    // any monitor fails the whole composite (null return) instead of
    // leaving a black rectangle that masquerades as a successful capture.
    // Public so tests can inject a failing fake monitor (B1).
    static QPixmap compositeDesktop(const QList<QRect>& physRects,
                                    const std::function<QPixmap(int)>& grab);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void adjustDevicePixelRatio(QPixmap& pixmap);
    QWidget* createMonitorPreviews(const QPixmap& fullScreenshot);
    void cancelMonitorSelection();
    void moveHighlightedMonitorPreview(int offset);
    int previewIndexForMonitor(int monitorIndex) const;
    void selectHighlightedMonitorPreview();
    void selectMonitor(int monitorIndex);
    void setHighlightedMonitorPreview(int previewIndex);

public:
    QPixmap cropToMonitor(const QPixmap& fullScreenshot,
                          int monitorIndex,
                          bool* ok = nullptr);
    static QRect monitorRegionInDesktop(int monitorIndex);
    QPixmap createMonitorThumbnail(const QPixmap& fullScreenshot,
                                   const QRect& region,
                                   int maxWidth,
                                   int maxHeight);
    QPixmap createMonitorThumbnailForIndex(const QPixmap& fullScreenshot,
                                           int monitorIndex,
                                           int maxWidth,
                                           int maxHeight);

private:
    QPixmap windowsScreenshot(int wid);
    QPixmap x11LegacyScreenshot();
    QPixmap unixScreenshot(bool& ok);

    DesktopInfo m_info;
    QPixmap Screenshot;
    int m_selectedMonitor;
    int m_highlightedMonitorPreview;
    QList<MonitorPreview*> m_monitorPreviews;
    QEventLoop* m_monitorSelectionLoop;
    bool m_userCancelled;
    static bool m_monitorSelectionActive;
};
