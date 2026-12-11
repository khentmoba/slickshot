// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QString>
#include <QWidget>
#include <functional>

class QPixmap;

bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix = "");
QString ShowSaveFileDialog(const QString& title, const QString& directory);
bool saveToClipboardMime(const QPixmap& capture, const QString& imageType);
// Clipboard write only (no notification, no save-after-copy file): used by
// the daemon receiver, whose sender already performed those side effects
// locally -- running them again would duplicate the notification and (with
// saveAfterCopy) write a second renumbered file.
bool writeCaptureToClipboard(const QPixmap& capture);
bool saveToClipboard(const QPixmap& capture);
// GNOME Wayland: keeps the widget alive until clipboard data is fetched
bool saveToClipboardGnomeWorkaround(const QPixmap& pixmap, QWidget* keepAlive);
bool saveToFilesystemGUI(const QPixmap& capture);
bool saveToFilesystemGUI(
  const QPixmap& capture,
  const std::function<QString(const QString& title, const QString& path)>&
    promptSavePath);
