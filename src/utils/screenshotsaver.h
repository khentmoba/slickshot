// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QByteArray>
#include <QString>
#include <QWidget>
#include <functional>

class QPixmap;

bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix = "");
// Bytes variant of saveToFilesystem(): writes already-encoded PNG bytes
// (when the resolved extension is png, the common case) instead of
// re-encoding the pixmap, so exportCapture()'s raw+save tasks share one
// encode. Falls back to encoding from the pixmap for any other format.
bool saveToFilesystemBytes(const QPixmap& capture,
                           const QByteArray& pngBytes,
                           const QString& path,
                           const QString& messagePrefix = "");
QString ShowSaveFileDialog(const QString& title, const QString& directory);
bool saveToClipboardMime(const QPixmap& capture,
                         const QString& imageType,
                         const QByteArray& preencodedPngBytes = {});
// Clipboard write only (no notification, no save-after-copy file): used by
// the daemon receiver, whose sender already performed those side effects
// locally -- running them again would duplicate the notification and (with
// saveAfterCopy) write a second renumbered file. preencodedPngBytes (when
// non-empty) is the export's pool encode, reused by the PNG mime paths
// instead of a second synchronous encode (audit P2).
bool writeCaptureToClipboard(const QPixmap& capture,
                             const QByteArray& preencodedPngBytes = {});
bool saveToClipboard(const QPixmap& capture);
// GNOME Wayland: keeps the widget alive until clipboard data is fetched
bool saveToClipboardGnomeWorkaround(const QPixmap& pixmap, QWidget* keepAlive);
bool saveToFilesystemGUI(const QPixmap& capture);
bool saveToFilesystemGUI(
  const QPixmap& capture,
  const std::function<QString(const QString& title, const QString& path)>&
    promptSavePath);
// Bytes variant of the GUI save: after the user confirms `savePath` in the
// dialog (promptSavePath), writes the already-encoded PNG bytes when they
// are the requested format, instead of re-encoding. The dialog path never
// renumbers, so the bytes land at the confirmed path exactly once.
bool saveToFilesystemGUIBytes(
  const QPixmap& capture,
  const QByteArray& pngBytes,
  const std::function<QString(const QString& title, const QString& path)>&
    promptSavePath);
// Full save-after-copy tail shared by saveToClipboard(): clipboard write
// (bytes-aware) + notification + optional save-after-copy file. The bytes
// overload lets exportCapture()'s raw task feed the copy tail the same
// encode it already produced.
bool saveToClipboardBytes(const QPixmap& capture, const QByteArray& pngBytes);
