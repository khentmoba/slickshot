// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "modificationcommand.h"
#include "capturewidget.h"

ModificationCommand::ModificationCommand(
  CaptureWidget* captureWidget,
  CaptureToolObjects&& captureToolObjects,
  CaptureToolObjects&& captureToolObjectsBackup)
  : m_captureToolObjects(std::move(captureToolObjects))
  , m_captureToolObjectsBackup(std::move(captureToolObjectsBackup))
  , m_captureWidget(captureWidget)
{}

void ModificationCommand::undo()
{
    m_captureWidget->setCaptureToolObjects(m_captureToolObjectsBackup);
}

void ModificationCommand::redo()
{
    if (m_skipFirstRedo) {
        m_skipFirstRedo = false;
        return;
    }
    m_captureWidget->setCaptureToolObjects(m_captureToolObjects);
}
