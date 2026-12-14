// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "modificationcommand.h"
#include "capturewidget.h"
#include "tools/capturetool.h"

namespace {
// Single retained-volume estimator (1 unit ~= 1 KiB). Path tools charge a
// flat estimate scaled by their bounding box's *long* side (a sparse
// diagonal must not be charged like a dense fill), effect tools charge
// their cached image size.
qint64 stateVolume(const CaptureToolObjects& state)
{
    qint64 volume = 0;
    for (const QPointer<CaptureTool>& tool : state.captureToolObjects()) {
        if (!tool) {
            continue;
        }
        volume += 64;
        switch (tool->type()) {
            case CaptureTool::TYPE_PENCIL:
            case CaptureTool::TYPE_DRAWER:
            case CaptureTool::TYPE_MARKER: {
                // Audit: one boundingRect() call per tool instead of two;
                // this estimator runs for every retained undo command on
                // every push.
                const QRect bounds = tool->boundingRect();
                volume += qMax(bounds.width(), bounds.height()) * 4;
                break;
            }
            case CaptureTool::TYPE_PIXELATE:
            case CaptureTool::TYPE_INVERT: {
                const QSize size = tool->boundingRect().size();
                volume +=
                  (static_cast<qint64>(size.width()) * size.height() * 4) /
                  1024;
                break;
            }
            default:
                break;
        }
    }
    return volume;
}
} // namespace

ModificationCommand::ModificationCommand(
  CaptureWidget* captureWidget,
  CaptureToolObjects&& captureToolObjects,
  CaptureToolObjects&& captureToolObjectsBackup)
  : m_captureToolObjects(std::move(captureToolObjects))
  , m_captureToolObjectsBackup(std::move(captureToolObjectsBackup))
  , m_captureWidget(captureWidget)
{}

qint64 ModificationCommand::retainedVolume() const
{
    return stateVolume(m_captureToolObjects) +
           stateVolume(m_captureToolObjectsBackup);
}

CaptureToolObjects ModificationCommand::afterStateCopy() const
{
    return CaptureToolObjects(m_captureToolObjects);
}

CaptureToolObjects ModificationCommand::beforeStateCopy() const
{
    return CaptureToolObjects(m_captureToolObjectsBackup);
}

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
