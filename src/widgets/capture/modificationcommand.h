// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "capturetoolobjects.h"
#include <QUndoCommand>
#include <QtGlobal>

class CaptureWidget;

class ModificationCommand : public QUndoCommand
{
public:
    // Takes the outgoing lists by move (pushObjectsStateToUndoStack
    // clears the backup right after) so a commit does not deep-copy the
    // whole tool list up to three times: the widget's backup snapshot,
    // then this command's two member assignments. The undo stack now
    // owns the moved-in lists; the widget's backup is left empty.
    ModificationCommand(CaptureWidget* captureWidget,
                        CaptureToolObjects&& captureToolObjects,
                        CaptureToolObjects&& captureToolObjectsBackup);

    virtual void undo() override;
    virtual void redo() override;

    // Estimated retained volume of both snapshots (the single estimator,
    // 1 unit ~= 1 KiB); used by the stack's volume guard to prune oldest
    // commands under memory pressure.
    qint64 retainedVolume() const;

    // Deep copies of both snapshots for rebuilding the stack under the
    // volume guard (QUndoStack offers no per-command removal, and
    // command(i) is const with stack ownership, so survivors must be
    // re-created; like every fresh command they skip their first redo,
    // which is correct because their state is already applied).
    CaptureToolObjects afterStateCopy() const;
    CaptureToolObjects beforeStateCopy() const;

private:
    CaptureToolObjects m_captureToolObjects;
    CaptureToolObjects m_captureToolObjectsBackup;
    CaptureWidget* m_captureWidget;
    bool m_skipFirstRedo{ true };
};
