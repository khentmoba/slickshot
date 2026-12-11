// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "globalvalues.h"

#include <QApplication>
#include <QFontMetrics>
#if defined(Q_OS_MACOS)
#include <QOperatingSystemVersion>
#endif

int GlobalValues::buttonBaseSize()
{
    // Called from paint paths (launcher delegate, notifier box) where
    // rebuilding QFontMetrics on every call is wasted work; the app font
    // rarely changes, so cache the size and recompute only when it does.
    static int cachedSize = 0;
    static QFont cachedFont;
    if (qApp == nullptr) {
        // Pre-init call (static-init order, tests): fall back to a literal.
        return cachedSize != 0 ? cachedSize : 24;
    }
    const QFont& current = qApp->font();
    if (cachedSize == 0 || cachedFont != current) {
        cachedFont = current;
        cachedSize = QFontMetrics(current).lineSpacing() * 2.2;
    }
    return cachedSize;
}

QString GlobalValues::versionNumberString(const QString& version)
{
    // Strip a single leading 'v' only: replace("v","") corrupted suffixes
    // like "-dev" (v1.2.3-dev -> 1.2.3-de).
    QString result = version;
    if (result.startsWith(QLatin1Char('v'))) {
        result.remove(0, 1);
    }
    return result;
}

QString GlobalValues::versionInfo()
{
    return QStringLiteral("SlickShot " APP_VERSION " (" FLAMESHOT_GIT_HASH ")"
                          "\nCompiled with Qt " QT_VERSION_STR);
}

QString GlobalValues::iconPath()
{
#if USE_MONOCHROME_ICON
    return QString(":img/app/slickshot.monochrome.svg");
#else
    return { ":img/app/slickshot.svg" };
#endif
}

QString GlobalValues::iconPathPNG()
{
#if USE_MONOCHROME_ICON
    return QString(":img/app/slickshot.monochrome.png");
#else
    return { ":img/app/slickshot.png" };
#endif
}

QString GlobalValues::trayIconPath()
{
#if defined(Q_OS_MACOS)
    auto currentMacOsVersion = QOperatingSystemVersion::current();
    if (currentMacOsVersion >= QOperatingSystemVersion::MacOSBigSur) {
        return { ":img/app/slickshot.mask.png" };
    }
#endif
#if USE_MONOCHROME_ICON
    return { ":img/app/slickshot.monochrome.png" };
#else
    return { ":img/app/slickshot.png" };
#endif
}
