// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include "tools/abstracttwopointtool.h"

#include <QPainter>
#include <QPainterPath>
#include <QPointer>

class QComboBox;

class ArrowTool : public AbstractTwoPointTool
{
    Q_OBJECT
public:
    explicit ArrowTool(QObject* parent = nullptr);

    QIcon icon(const QColor& background, bool inEditor) const override;
    QString name() const override;
    QString description() const override;
    QRect boundingRect() const override;
    void move(const QPoint& pos) override;
    QWidget* configurationWidget() override;

    CaptureTool* copy(QObject* parent = nullptr) override;
    void process(QPainter& painter, const QPixmap& pixmap) override;
    void drawMove(const QPoint& p) override;
    void drawMoveWithAdjustment(const QPoint& p) override;
    void onSizeChanged(int size) override;

protected:
    void copyParams(const ArrowTool* from, ArrowTool* to);
    CaptureTool::Type type() const override;

public slots:
    void pressed(CaptureContext& context) override;

private slots:
    void setArrowStyle(int style);

private:
    enum class ArrowStyle
    {
        Default = 0,
        Curved = 1,
    };

    QPainterPath arrowHeadPath() const;

    QPainterPath m_arrowPath;
    ArrowStyle m_arrowStyle = ArrowStyle::Default;
    bool m_reverseArrow = false;
    // Head geometry is a pure function of (head, tail, thickness, style,
    // reversed); caching it keyed on those values lets boundingRect() and
    // process() share one build per distinct geometry instead of rebuilding
    // after every drawMove cleared it.
    mutable QPainterPath m_cachedHead;
    mutable bool m_cachedHeadValid = false;
    mutable QPoint m_cachedHeadPoint;
    mutable QPoint m_cachedTailPoint;
    mutable int m_cachedHeadThickness = -1;
    mutable ArrowStyle m_cachedHeadStyle = ArrowStyle::Default;
    mutable bool m_cachedHeadReversed = false;
    // Reused across toggles instead of rebuilding the widget subtree per
    // activation (the combo index is re-seeded from m_arrowStyle).
    QPointer<QWidget> m_confW;
    QPointer<QComboBox> m_styleSelector;
};
