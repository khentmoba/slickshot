// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstracttwopointtool.h"

class MarkerTool : public AbstractTwoPointTool
{
    Q_OBJECT
public:
    // Thickness baked into MarkerTool::size() beyond the user-facing size;
    // callers must not feed size() back as a user size without subtracting it.
    static constexpr int kThicknessPadding = 14;

    explicit MarkerTool(QObject* parent = nullptr);

    QIcon icon(const QColor& background, bool inEditor) const override;
    QString name() const override;
    QString description() const override;
    QRect mousePreviewRect(const CaptureContext& context) const override;

    CaptureTool* copy(QObject* parent = nullptr) override;
    void onSizeChanged(int size) override;
    void process(QPainter& painter, const QPixmap& pixmap) override;
    void paintMousePreview(QPainter& painter,
                           const CaptureContext& context) override;

protected:
    CaptureTool::Type type() const override;

public slots:
    void drawStart(const CaptureContext& context) override;
    void pressed(CaptureContext& context) override;
};
