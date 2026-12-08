// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstractactiontool.h"

// The Select tool does not draw anything. It only marks that the capture
// editor should let the user pick up annotations that are already on the
// canvas, so they can be moved, restyled or deleted.
class SelectTool : public AbstractActionTool
{
    Q_OBJECT
public:
    explicit SelectTool(QObject* parent = nullptr);

    bool closeOnButtonPressed() const override;
    bool isSelectable() const override;

    QIcon icon(const QColor& background, bool inEditor) const override;
    QString name() const override;
    CaptureTool::Type type() const override;
    QString description() const override;

    CaptureTool* copy(QObject* parent = nullptr) override;

public slots:
    void pressed(CaptureContext& context) override;
};
