// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "circlecounttool.h"
#include "utils/colorutils.h"
#include "utils/confighandler.h"

#include <QPainter>
#include <QPainterPath>

namespace {
#define PADDING_VALUE 2
#define THICKNESS_OFFSET 15
int const MIN_COUNTER = 1;
int const MAX_COUNTER = 999;
}

namespace {
// Audit D3: one namespace-scope flag shared by ctor and copy().
thread_local bool s_skipConfigReads = false;
} // namespace

CircleCountTool::CircleCountTool(QObject* parent)
  : AbstractTwoPointTool(parent)
  , m_valid(false)
{
    // Audit: copyParams latches m_drawOutline from the source; skip the
    // config read on the undo-snapshot path. Read through the singleton
    // (GUI-thread only) instead of a fresh temporary per tool button.
    if (!s_skipConfigReads) {
        m_drawOutline =
          ConfigHandler::getInstance()->drawCircleCounterOutline();
    }
}

QIcon CircleCountTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "circlecount-outline.svg");
}

QString CircleCountTool::info()
{
    m_tempString = QString("%1 - %2").arg(name(), count());
    return m_tempString;
}

bool CircleCountTool::isValid() const
{
    return m_valid;
}

QRect CircleCountTool::mousePreviewRect(const CaptureContext& context) const
{
    int width = (context.toolSize + THICKNESS_OFFSET) * 2;
    QRect rect(0, 0, width, width);
    rect.moveCenter(context.mousePos);
    return rect;
}

QRect CircleCountTool::boundingRect() const
{
    if (!isValid()) {
        return {};
    }
    int bubble_size = size() + THICKNESS_OFFSET + PADDING_VALUE;

    int line_pos_min_x =
      std::min(points().first.x() - bubble_size, points().second.x());
    int line_pos_min_y =
      std::min(points().first.y() - bubble_size, points().second.y());
    int line_pos_max_x =
      std::max(points().first.x() + bubble_size, points().second.x());
    int line_pos_max_y =
      std::max(points().first.y() + bubble_size, points().second.y());

    return { line_pos_min_x,
             line_pos_min_y,
             line_pos_max_x - line_pos_min_x,
             line_pos_max_y - line_pos_min_y };
}

QString CircleCountTool::name() const
{
    return tr("Circle Counter");
}

CaptureTool::Type CircleCountTool::type() const
{
    return CaptureTool::TYPE_CIRCLECOUNT;
}

void CircleCountTool::copyParams(const CircleCountTool* from,
                                 CircleCountTool* to)
{
    AbstractTwoPointTool::copyParams(from, to);
    to->setCount(from->count());
    to->m_valid = from->m_valid;
    // copyParams is the latch: preserve the outline the source was drawn with
    // instead of the value the copy's constructor re-read from live config.
    // Carry the fitted-font cache too so undo snapshots do not refit.
    to->m_drawOutline = from->m_drawOutline;
    to->m_cachedFontSize = from->m_cachedFontSize;
    to->m_cachedCount = from->m_cachedCount;
    to->m_cachedBubbleSize = from->m_cachedBubbleSize;
    to->m_cachedFontFamily = from->m_cachedFontFamily;
}

QString CircleCountTool::description() const
{
    return tr("Add an autoincrementing counter bubble");
}

CaptureTool* CircleCountTool::copy(QObject* parent)
{
    const bool prev = s_skipConfigReads;
    s_skipConfigReads = true;
    auto* tool = new CircleCountTool(parent);
    s_skipConfigReads = prev;
    copyParams(this, tool);
    return tool;
}

void CircleCountTool::process(QPainter& painter, const QPixmap& pixmap)
{
    Q_UNUSED(pixmap)
    // save current pen, brush, and font state
    auto orig_pen = painter.pen();
    auto orig_brush = painter.brush();
    auto orig_font = painter.font();

    QColor contrastColor =
      ColorUtils::colorIsDark(color()) ? Qt::white : Qt::black;
    QColor antiContrastColor =
      ColorUtils::colorIsDark(color()) ? Qt::black : Qt::white;

    int bubble_size = size() + THICKNESS_OFFSET;

    QLineF line(points().first, points().second);
    // if the mouse is outside of the bubble, draw the pointer
    if (line.length() > bubble_size) {
        painter.setPen(QPen(color(), 0));
        painter.setBrush(color());

        int middleX = points().first.x();
        int middleY = points().first.y();

        QLineF normal = line.normalVector();
        normal.setLength(bubble_size);
        QPoint p1 = normal.p2().toPoint();
        QPoint p2(middleX - (p1.x() - middleX), middleY - (p1.y() - middleY));

        QPainterPath path;
        path.moveTo(points().first);
        path.lineTo(p1);
        path.lineTo(points().second);
        path.lineTo(p2);
        path.lineTo(points().first);
        painter.drawPath(path);
    }

    if (m_drawOutline) {
        painter.setPen(contrastColor);
        painter.setBrush(antiContrastColor);
        painter.drawEllipse(points().first,
                            bubble_size + PADDING_VALUE,
                            bubble_size + PADDING_VALUE);
    } else {
        painter.setPen(Qt::NoPen);
    }
    painter.setBrush(color());
    painter.drawEllipse(points().first, bubble_size, bubble_size);
    QRect textRect = QRect(points().first.x() - bubble_size / 2,
                           points().first.y() - bubble_size / 2,
                           bubble_size,
                           bubble_size);
    // Fitting the font takes repeated boundingRect() calls. Its result depends
    // only on the count, the bubble size and the font family, so cache it.
    int fontSize;
    if (m_cachedFontSize > 0 && m_cachedCount == count() &&
        m_cachedBubbleSize == bubble_size &&
        m_cachedFontFamily == orig_font.family()) {
        fontSize = m_cachedFontSize;
    } else {
        const QString text = QString::number(count());
        QFont f = orig_font;
        fontSize = bubble_size;
        f.setPixelSize(fontSize);
        f.setBold(true);
        painter.setFont(f);
        QRect bRect = painter.boundingRect(textRect, Qt::AlignCenter, text);
        while (bRect.width() > textRect.width()) {
            --fontSize;
            if (fontSize == 0) {
                break;
            }
            f.setPixelSize(fontSize);
            painter.setFont(f);
            bRect = painter.boundingRect(textRect, Qt::AlignCenter, text);
        }
        m_cachedFontSize = fontSize;
        m_cachedCount = count();
        m_cachedBubbleSize = bubble_size;
        m_cachedFontFamily = orig_font.family();
    }

    auto new_font = orig_font;
    new_font.setPixelSize(fontSize);
    new_font.setBold(true);
    painter.setFont(new_font);

    // Draw text
    painter.setPen(contrastColor);
    painter.drawText(textRect, Qt::AlignCenter, QString::number(count()));
    // restore original font, brush, and pen
    painter.setFont(orig_font);
    painter.setBrush(orig_brush);
    painter.setPen(orig_pen);
}

void CircleCountTool::paintMousePreview(QPainter& painter,
                                        const CaptureContext& context)
{
    // Do not mutate this (possibly prototype) tool's thickness during paint;
    // compute the preview from the context size. Keep the same width the
    // old onSizeChanged(toolSize + PADDING_VALUE) produced.
    auto const previewWidth =
      (context.toolSize + PADDING_VALUE + THICKNESS_OFFSET) * 2;
    painter.save();
    painter.setOpacity(0.35);
    painter.setPen(
      QPen(context.color, previewWidth, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(context.mousePos,
                     { context.mousePos.x() + 1, context.mousePos.y() + 1 });

    auto font = painter.font();
    font.setPixelSize(previewWidth / 2);
    font.setBold(true);
    painter.setFont(font);

    painter.setPen(QPen("white"));
    painter.drawText(QRect{ context.mousePos.x() - previewWidth / 2,
                            context.mousePos.y() - previewWidth / 2,
                            previewWidth,
                            previewWidth },
                     Qt::AlignCenter,
                     QString::number(context.circleCount));

    painter.restore();
}

bool CircleCountTool::handleMouseWheelEvent(int delta,
                                            bool adjustmentButtonPressed,
                                            CaptureContext& ctx)
{
    if (adjustmentButtonPressed) {
        ctx.circleCount =
          qBound(MIN_COUNTER, ctx.circleCount + delta, MAX_COUNTER);
    }
    return adjustmentButtonPressed;
}

void CircleCountTool::drawStart(const CaptureContext& context)
{
    // Clamp before assigning (and before advancing the context): the context
    // value is user-adjustable via the wheel and must never display as 0/-1
    // or 1000. setCount() clamps again as a backstop.
    const int requested = qBound(MIN_COUNTER, context.circleCount, MAX_COUNTER);
    setCount(requested);
    // ------------------------------------------------------------------
    // Temporary solution until the circle count variable removed from
    // the context altogether and made part of Circle count tool
    CaptureContext& ctx = const_cast<CaptureContext&>(context);
    ctx.circleCount = qBound(MIN_COUNTER, requested + 1, MAX_COUNTER);
    // ------------------------------------------------------------------
    AbstractTwoPointTool::drawStart(context);
    m_valid = true;
}

void CircleCountTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}
