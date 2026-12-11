// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QObject>

class FileNameHandler : public QObject
{
    Q_OBJECT
public:
    explicit FileNameHandler(QObject* parent = nullptr);

    QString parsedPattern();
    QString parseFilename(const QString& name);

    QString properScreenshotPath(QString filename,
                                 const QString& format = QString());

    // Atomically claim `path` via exclusive create (see .cpp). The probe
    // file is removed before returning true; callers commit immediately.
    static bool tryReservePath(const QString& path);

    static const int MAX_CHARACTERS = 70;

private:
    QString autoNumerateDuplicate(const QString& path);
};
