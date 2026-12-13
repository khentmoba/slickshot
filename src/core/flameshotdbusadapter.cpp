// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "flameshotdbusadapter.h"
#include "core/flameshot.h"
#include "core/flameshotdaemon.h"

FlameshotDBusAdapter::FlameshotDBusAdapter(QObject* parent)
  : QDBusAbstractAdaptor(parent)
{}

FlameshotDBusAdapter::~FlameshotDBusAdapter() = default;

void FlameshotDBusAdapter::captureScreen()
{
    if (auto* flameshot = Flameshot::instance()) {
        flameshot->gui(CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
    }
}

void FlameshotDBusAdapter::attachScreenshotToClipboard(const QByteArray& data)
{
    // Audit: instance() is null when the daemon was never started (public
    // DBus surface must degrade, not crash, on that path).
    if (auto* daemon = FlameshotDaemon::instance()) {
        daemon->attachScreenshotToClipboard(data);
    }
}

void FlameshotDBusAdapter::attachTextToClipboard(const QString& text,
                                                 const QString& notification)
{
    // DBus receiver: the sender already set its local clipboard and logged
    // the notification (see copyToClipboard), so write only here.
    if (auto* daemon = FlameshotDaemon::instance()) {
        daemon->attachTextToClipboard(
          text, notification, /*remoteReceiver=*/true);
    }
}

void FlameshotDBusAdapter::attachPin(const QByteArray& data)
{
    if (auto* daemon = FlameshotDaemon::instance()) {
        daemon->attachPin(data);
    }
}
