// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "capturetoolbutton.h"
#include <QObject>
#include <QRect>
#include <QRegion>
#include <QVector>

class CaptureToolButton;
class QFrame;
class QPoint;

class ButtonHandler : public QObject
{
    Q_OBJECT
public:
    ButtonHandler(const QVector<CaptureToolButton*>&,
                  QObject* parent = nullptr);
    explicit ButtonHandler(QObject* parent = nullptr);

    void hideSectionUnderMouse(const QPoint& p);

    bool isVisible() const;
    bool buttonsAreInside() const;
    size_t size() const;

    void setButtons(const QVector<CaptureToolButton*>&);
    bool contains(const QPoint& p) const;
    void updateScreenRegions(const QVector<QRect>& rects);
    void updateScreenRegions(const QRect& rect);

public slots:
    void updatePosition(const QRect& selection);
    void hide();
    void show();

private:
    QVector<QPoint> horizontalPoints(const QPoint& center,
                                     const int elements,
                                     const bool leftToRight) const;
    QVector<QPoint> verticalPoints(const QPoint& center,
                                   const int elements,
                                   const bool upToDown) const;

    int calculateShift(int elements, bool reverse) const;

    QRect intersectWithAreas(const QRect& rect);

    QVector<CaptureToolButton*> m_vectorButtons;
    QFrame* m_toolbarBackdrop = nullptr;

    QVector<QRect> m_screenRegions;

    QRect m_selection;
    QRect m_toolbarRect;

    int m_separator{ 0 };
    int m_buttonExtendedSize{ 0 };
    int m_buttonBaseSize{ 0 };

    bool m_buttonsAreInside{ false };
    bool m_blockedRight{ false };
    bool m_blockedLeft{ false };
    bool m_blockedBotton{ false };
    bool m_blockedTop{ false };
    bool m_oneHorizontalBlocked{ false };
    bool m_horizontalyBlocked{ false };
    bool m_allSidesBlocked{ false };

    // aux methods
    void init();
    void resetRegionTrack();
    void updateBlockedSides();
    void expandSelection();
    void positionButtonsInside(int index);
    void ensureSelectionMinimumSize();
    void moveButtonsToPoints(const QVector<QPoint>& points, int& index);
    void adjustHorizontalCenter(QPoint& center);
};
