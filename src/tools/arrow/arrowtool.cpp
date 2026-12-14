// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "arrowtool.h"
#include "utils/confighandler.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QWidget>
#include <cmath>

namespace {
const int ArrowWidth = 10;
const int ArrowHeight = 18;
const int MinArrowStyle = 0;
const int MaxArrowStyle = 1;

bool isValidArrowStyle(int style)
{
    return style >= MinArrowStyle && style <= MaxArrowStyle;
}

QPainterPath getArrowHead(QPoint p1, QPoint p2, const int thickness)
{
    QLineF base(p1, p2);
    // Create the vector for the position of the base  of the arrowhead
    QLineF temp(QPoint(0, 0), p2 - p1);
    int val = ArrowHeight + thickness * 4;
    if (base.length() < (val - thickness * 2)) {
        val = static_cast<int>(base.length() + thickness * 2);
    }
    temp.setLength(base.length() + thickness * 2 - val);
    // Move across the line up to the head
    QPointF bottomTranslation(temp.p2());

    // Rotate base of the arrowhead
    base.setLength(ArrowWidth + thickness * 2);
    base.setAngle(base.angle() + 90);
    // Move to the correct point
    QPointF temp2 = p1 - base.p2();
    // Center it
    QPointF centerTranslation((temp2.x() / 2), (temp2.y() / 2));

    base.translate(bottomTranslation);
    base.translate(centerTranslation);

    QPainterPath path;
    path.moveTo(p2);
    path.lineTo(base.p1());
    path.lineTo(base.p2());
    path.lineTo(p2);
    return path;
}

// gets a shorter line to prevent overlap in the point of the arrow
QLine getShorterLine(QPoint p1, QPoint p2, const int thickness)
{
    QLineF l(p1, p2);
    int val = ArrowHeight + thickness * 4;
    if (l.length() < (val - thickness * 2)) {
        // here should be 0, but then we lose "angle", so this is hack, but
        // looks not very bad
        val = thickness / 4;
        l.setLength(val);
    } else {
        l.setLength(l.length() + thickness * 2 - val);
    }
    return l.toLine();
}

QPainterPath getCurvedArrowHead(QPointF p1, QPointF p2, const int thickness)
{
    QLineF line(p1, p2);
    if (line.length() <= 0) {
        return {};
    }

    const QPointF direction = (p2 - p1) / line.length();
    const QPointF normal(-direction.y(), direction.x());
    const QPointF baseCenter =
      getShorterLine(p1.toPoint(), p2.toPoint(), thickness).p2();
    const qreal halfWidth = (ArrowWidth + thickness * 2) / 2.0;
    const qreal baseDistance = QLineF(baseCenter, p2).length();
    const qreal notchDepth = std::min<qreal>(baseDistance * 0.45, halfWidth);

    const QPointF baseLeft = baseCenter + normal * halfWidth;
    const QPointF baseRight = baseCenter - normal * halfWidth;
    const QPointF notch = baseCenter + direction * notchDepth;
    const QPointF leftControl = baseCenter + normal * halfWidth * 0.25;
    const QPointF rightControl = baseCenter - normal * halfWidth * 0.25;

    QPainterPath path;
    path.moveTo(p2);
    path.lineTo(baseLeft);
    path.quadTo(leftControl, notch);
    path.quadTo(rightControl, baseRight);
    path.lineTo(p2);
    return path;
}

QLineF getCurvedArrowShaft(QPointF p1, QPointF p2, const int thickness)
{
    QLineF line(p1, p2);
    if (line.length() <= 0) {
        return {};
    }

    const QPointF direction = (p2 - p1) / line.length();
    QLineF shaft(getShorterLine(p1.toPoint(), p2.toPoint(), thickness));
    const qreal notchDepth =
      std::min<qreal>(QLineF(shaft.p2(), p2).length() * 0.45,
                      (ArrowWidth + thickness * 2) / 2.0);
    constexpr qreal overlap = 1.0;

    // The curved head has a concave back, so extend the straight shaft
    // slightly into the head to avoid a visible gap without leaking past
    // the head outline at large thicknesses.
    shaft.setP2(shaft.p2() + direction * (notchDepth + overlap));
    return shaft;
}

} // unnamed namespace

namespace {
// Audit D3: one namespace-scope flag shared by ctor and copy() --
// function-local thread_locals in each would be distinct variables and
// the skip would never reach the ctor.
thread_local bool s_skipConfigReads = false;
} // namespace

ArrowTool::ArrowTool(QObject* parent)
  : AbstractTwoPointTool(parent)
{
    // Audit P7: read both values through the singleton instead of a fresh
    // temporary ConfigHandler/QSettings on the activation path.
    // Audit: copy() constructs this then latches source state in
    // copyParams(); re-reading config on every undo snapshot is wasted IO.
    if (!s_skipConfigReads) {
        ConfigHandler* config = ConfigHandler::getInstance();
        const int configuredArrowStyle = config->arrowStyle();
        if (isValidArrowStyle(configuredArrowStyle)) {
            m_arrowStyle = static_cast<ArrowStyle>(configuredArrowStyle);
        }
        m_reverseArrow = config->reverseArrow();
    }
    setPadding(ArrowWidth / 2);
    m_supportsOrthogonalAdj = true;
    m_supportsDiagonalAdj = true;
}

QIcon ArrowTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "arrow-bottom-left.svg");
}
QString ArrowTool::name() const
{
    return tr("Arrow");
}

CaptureTool::Type ArrowTool::type() const
{
    return CaptureTool::TYPE_ARROW;
}

QString ArrowTool::description() const
{
    return tr("Set the Arrow as the paint tool");
}

QPainterPath ArrowTool::arrowHeadPath() const
{
    const auto pts = points();
    const QPoint head = m_reverseArrow ? pts.second : pts.first;
    const QPoint tail = m_reverseArrow ? pts.first : pts.second;
    // Audit: a near-zero-length drag (first pixels of the press) must not
    // paint a full arrowhead. The curved style already early-outs on zero
    // length; the default style did not, producing an oversized blob that
    // only corrected once the drag grew.
    if (head == tail) {
        m_cachedHead = QPainterPath();
        m_cachedHeadValid = false;
        m_cachedHeadPoint = head;
        m_cachedTailPoint = tail;
        m_cachedHeadThickness = size();
        m_cachedHeadStyle = m_arrowStyle;
        m_cachedHeadReversed = m_reverseArrow;
        return m_cachedHead;
    }
    if (m_cachedHeadValid && m_cachedHeadPoint == head &&
        m_cachedTailPoint == tail && m_cachedHeadThickness == size() &&
        m_cachedHeadStyle == m_arrowStyle &&
        m_cachedHeadReversed == m_reverseArrow) {
        return m_cachedHead;
    }
    m_cachedHead = m_arrowStyle == ArrowStyle::Default
                     ? getArrowHead(head, tail, size())
                     : getCurvedArrowHead(head, tail, size());
    m_cachedHeadValid = !m_cachedHead.isEmpty();
    m_cachedHeadPoint = head;
    m_cachedTailPoint = tail;
    m_cachedHeadThickness = size();
    m_cachedHeadStyle = m_arrowStyle;
    m_cachedHeadReversed = m_reverseArrow;
    return m_cachedHead;
}

QRect ArrowTool::boundingRect() const
{
    if (!isValid()) {
        return {};
    }

    int offset = size() <= 1 ? 1 : static_cast<int>(round(size() / 2 + 0.5));

    const auto pts = points();
    // get min and max arrow pos
    int min_x = pts.first.x();
    int min_y = pts.first.y();
    int max_x = pts.first.x();
    int max_y = pts.first.y();
    const QPainterPath headPath = arrowHeadPath();
    for (int i = 0; i < headPath.elementCount(); i++) {
        QPointF pt = headPath.elementAt(i);
        if (static_cast<int>(pt.x()) < min_x) {
            min_x = static_cast<int>(pt.x());
        }
        if (static_cast<int>(pt.y()) < min_y) {
            min_y = static_cast<int>(pt.y());
        }
        if (static_cast<int>(pt.x()) > max_x) {
            max_x = static_cast<int>(pt.x());
        }
        if (static_cast<int>(pt.y()) > max_y) {
            max_y = static_cast<int>(pt.y());
        }
    }

    // get min and max line pos
    int line_pos_min_x =
      std::min(std::min(pts.first.x(), pts.second.x()), min_x);
    int line_pos_min_y =
      std::min(std::min(pts.first.y(), pts.second.y()), min_y);
    int line_pos_max_x =
      std::max(std::max(pts.first.x(), pts.second.x()), max_x);
    int line_pos_max_y =
      std::max(std::max(pts.first.y(), pts.second.y()), max_y);

    QRect rect = QRect(line_pos_min_x - offset,
                       line_pos_min_y - offset,
                       line_pos_max_x - line_pos_min_x + offset * 2,
                       line_pos_max_y - line_pos_min_y + offset * 2);

    return rect.normalized();
}

void ArrowTool::move(const QPoint& pos)
{
    AbstractTwoPointTool::move(pos);
    // The headPath cache is keyed on the current points and rebuilds itself
    // on the next boundingRect()/process(); nothing to clear here.
}

void ArrowTool::drawMove(const QPoint& p)
{
    AbstractTwoPointTool::drawMove(p);
}

void ArrowTool::drawMoveWithAdjustment(const QPoint& p)
{
    AbstractTwoPointTool::drawMoveWithAdjustment(p);
}

void ArrowTool::onSizeChanged(int size)
{
    AbstractTwoPointTool::onSizeChanged(size);
    // The cached head was built for the old thickness; clearing it makes
    // boundingRect() recompute the head (same fallback move() uses) so
    // repaint/clip rects cannot go stale when a selected arrow is resized.
    m_arrowPath = QPainterPath();
}

QWidget* ArrowTool::configurationWidget()
{
    // Reuse the existing widget when alive (UtilityPanel deleteLater()s
    // the adopted widget on switch/clear; rebuilding per toggle churned
    // the interaction path). Re-seed the selector from m_arrowStyle.
    if (!m_confW.isNull()) {
        if (!m_styleSelector.isNull()) {
            const QSignalBlocker blocker(m_styleSelector);
            m_styleSelector->setCurrentIndex(static_cast<int>(m_arrowStyle));
        }
        return m_confW;
    }
    auto* widget = new QWidget();
    auto* layout = new QHBoxLayout(widget);
    auto* label = new QLabel(tr("Arrow style:"), widget);
    auto* styleSelector = new QComboBox(widget);
    styleSelector->setFocusPolicy(Qt::NoFocus);

    styleSelector->addItem(tr("Default"));
    styleSelector->addItem(tr("Curved"));
    styleSelector->setCurrentIndex(static_cast<int>(m_arrowStyle));
    connect(styleSelector,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &ArrowTool::setArrowStyle);

    layout->addWidget(label);
    layout->addWidget(styleSelector);

    m_confW = widget;
    m_styleSelector = styleSelector;
    return widget;
}

CaptureTool* ArrowTool::copy(QObject* parent)
{
    // The ctor would re-read live config (style/reverse) that copyParams
    // overwrites anyway; skip the QSettings read on this hot snapshot path.
    const bool prev = s_skipConfigReads;
    s_skipConfigReads = true;
    auto* tool = new ArrowTool(parent);
    s_skipConfigReads = prev;
    copyParams(this, tool);
    return tool;
}

void ArrowTool::copyParams(const ArrowTool* from, ArrowTool* to)
{
    AbstractTwoPointTool::copyParams(from, to);
    to->m_arrowPath = from->m_arrowPath;
    to->m_arrowStyle = from->m_arrowStyle;
    // copyParams is the latch: the copied tool must keep the head direction
    // drawn by the source, not whatever reverseArrow is configured with now
    // (the copy's constructor re-reads the live setting).
    to->m_reverseArrow = from->m_reverseArrow;
    to->m_cachedHead = from->m_cachedHead;
    to->m_cachedHeadValid = from->m_cachedHeadValid;
    to->m_cachedHeadPoint = from->m_cachedHeadPoint;
    to->m_cachedTailPoint = from->m_cachedTailPoint;
    to->m_cachedHeadThickness = from->m_cachedHeadThickness;
    to->m_cachedHeadStyle = from->m_cachedHeadStyle;
    to->m_cachedHeadReversed = from->m_cachedHeadReversed;
}

void ArrowTool::process(QPainter& painter, const QPixmap& pixmap)
{
    // points() returns the pair by value; copy it once and take values from
    // the copy. Binding const QPoint& to a subobject of that temporary would
    // dangle (no lifetime extension through member access).
    const auto pts = points();
    const QPoint head = m_reverseArrow ? pts.second : pts.first;
    const QPoint tail = m_reverseArrow ? pts.first : pts.second;

    Q_UNUSED(pixmap)
    // Audit: skip painting a zero/tiny arrow entirely (see arrowHeadPath).
    if (head == tail) {
        m_arrowPath = QPainterPath();
        return;
    }
    painter.setPen(QPen(color(), size()));
    if (m_arrowStyle == ArrowStyle::Default) {
        painter.drawLine(getShorterLine(head, tail, size()));
        m_arrowPath = arrowHeadPath();
        painter.fillPath(m_arrowPath, QBrush(color()));
        return;
    }

    painter.setPen(QPen(color(), size(), Qt::SolidLine, Qt::FlatCap));
    painter.drawLine(getCurvedArrowShaft(head, tail, size()));
    m_arrowPath = arrowHeadPath();
    painter.fillPath(m_arrowPath, QBrush(color()));
}

void ArrowTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}

void ArrowTool::setArrowStyle(int style)
{
    if (!isValidArrowStyle(style)) {
        style = static_cast<int>(ArrowStyle::Default);
    }
    m_arrowStyle = static_cast<ArrowStyle>(style);
    ConfigHandler().setArrowStyle(style);
}
