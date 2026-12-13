// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2021 Yuriy Puchkov <yuriy.puchkov@namecheap.com>

#pragma once

#include <QPoint>

class QScreen;

class QGuiAppCurrentScreen
{
public:
    explicit QGuiAppCurrentScreen();
    QScreen* currentScreen();
    QScreen* currentScreen(const QPoint& pos);
    // Audit: no primary-screen fallback and no logging. For sampling and
    // targeting checks that must distinguish "cursor on no screen" from
    // the primary screen (and must not spam the log on every mouse move).
    QScreen* currentScreenOrNull();
    QScreen* currentScreenOrNull(const QPoint& pos);

private:
    QScreen* screenAt(const QPoint& pos);

    // class members
private:
    QScreen* m_currentScreen;
};
