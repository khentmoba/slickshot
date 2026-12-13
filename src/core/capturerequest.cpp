// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "capturerequest.h"

#include <QDebug>
#include <utility>

CaptureRequest::CaptureRequest(CaptureRequest::CaptureMode mode,
                               const uint delay,
                               QVariant data,
                               CaptureRequest::ExportTask tasks)
  : m_mode(mode)
  // Audit: saturate the delay at 10 minutes so an out-of-range value from
  // any caller cannot park the process (the CLI checker rejects these
  // earlier; this is the backstop for programmatic callers).
  , m_delay(delay > 600000u ? 600000u : delay)
  , m_tasks(tasks)
  , m_data(std::move(data))
  , m_selectedMonitor(-1)
  , m_hasSelectedMonitor(false)
{}

CaptureRequest::CaptureMode CaptureRequest::captureMode() const
{
    return m_mode;
}

uint CaptureRequest::delay() const
{
    return m_delay;
}

QString CaptureRequest::path() const
{
    return m_path;
}

QVariant CaptureRequest::data() const
{
    return m_data;
}

CaptureRequest::ExportTask CaptureRequest::tasks() const
{
    return m_tasks;
}

QRect CaptureRequest::initialSelection() const
{
    return m_initialSelection;
}

QRect CaptureRequest::pinWindowGeometry() const
{
    return m_pinWindowGeometry;
}

void CaptureRequest::addTask(CaptureRequest::ExportTask task)
{
    if (task & SAVE) {
        // SAVE needs a path (see addSaveTask). Throwing here would abort
        // the process if it ever bubbled out of a Qt slot, so strip the
        // SAVE bit with a warning instead: a misuse becomes a no-op for
        // SAVE (other bits in a combined mask still apply), not a crash
        // and not a SAVE-without-path.
        qWarning() << "CaptureRequest::addTask(SAVE) ignored; "
                      "use addSaveTask(path)";
        task = static_cast<ExportTask>(static_cast<int>(task) &
                                       ~static_cast<int>(SAVE));
    }
    m_tasks |= task;
}

void CaptureRequest::removeTask(ExportTask task)
{
    m_tasks = static_cast<ExportTask>(static_cast<int>(m_tasks) &
                                      ~static_cast<int>(task));
}

void CaptureRequest::addSaveTask(const QString& path)
{
    m_tasks |= SAVE;
    m_path = path;
}

void CaptureRequest::addPinTask(const QRect& pinWindowGeometry)
{
    m_tasks |= PIN;
    m_pinWindowGeometry = pinWindowGeometry;
}

void CaptureRequest::setInitialSelection(const QRect& selection)
{
    m_initialSelection = selection;
}

void CaptureRequest::setSelectedMonitor(int monitorIndex)
{
    m_selectedMonitor = monitorIndex;
    m_hasSelectedMonitor = true;
}

int CaptureRequest::selectedMonitor() const
{
    return m_selectedMonitor;
}

bool CaptureRequest::hasSelectedMonitor() const
{
    return m_hasSelectedMonitor;
}
