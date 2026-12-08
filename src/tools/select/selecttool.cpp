// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "selecttool.h"

#include <QPainter>

SelectTool::SelectTool(QObject* parent)
  : AbstractActionTool(parent)
{}

bool SelectTool::closeOnButtonPressed() const
{
    return false;
}

bool SelectTool::isSelectable() const
{
    return true;
}

QIcon SelectTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "cursor-select.svg");
}

QString SelectTool::name() const
{
    return tr("Select");
}

CaptureTool::Type SelectTool::type() const
{
    return CaptureTool::TYPE_SELECT;
}

QString SelectTool::description() const
{
    return tr("Select, move or delete an annotation. Double-click text to "
              "edit it.");
}

CaptureTool* SelectTool::copy(QObject* parent)
{
    return new SelectTool(parent);
}

void SelectTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}
