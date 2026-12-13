// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "pathinfo.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>

const QString PathInfo::whiteIconPath()
{
    return QStringLiteral(":/img/material/white/");
}

const QString PathInfo::blackIconPath()
{
    return QStringLiteral(":/img/material/black/");
}

QStringList PathInfo::translationsPaths()
{
    // Audit: guard the pre-init case (qApp is null before the application
    // object exists), matching ConfigHandler/CommandLineParser. Callers
    // all run after init today; this keeps the helper safe for tests and
    // early startup code.
    const QString binaryPath =
      qApp != nullptr ? QFileInfo(qApp->applicationDirPath()).absoluteFilePath()
                      : QStringLiteral(".");
    QString trPath = QDir::toNativeSeparators(binaryPath + "/translations");
#if defined(Q_OS_UNIX)
    return QStringList()
#if defined(Q_OS_MACOS)
           // Inside the app bundle: Contents/MacOS/../Resources/translations
           << QDir::cleanPath(binaryPath + "/../Resources/translations")
#endif
           << QStringLiteral(APP_PREFIX) + "/share/flameshot/translations"
           << trPath << QStringLiteral("/usr/share/flameshot/translations")
           << QStringLiteral("/usr/local/share/flameshot/translations");
#endif
    return QStringList() << trPath;
}
