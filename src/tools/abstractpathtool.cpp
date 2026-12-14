// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "abstractpathtool.h"

#include <cmath>

AbstractPathTool::AbstractPathTool(QObject* parent)
  : CaptureTool(parent)
  , m_thickness(1)
  , m_padding(0)
{}

void AbstractPathTool::copyParams(const AbstractPathTool* from,
                                  AbstractPathTool* to)
{
    to->m_color = from->m_color;
    to->m_thickness = from->m_thickness;
    to->m_padding = from->m_padding;
    to->m_pos = from->m_pos;
    // Audit: bounds were never copied, so a snapshot had stale m_pathArea
    // until boundingRect() happened to recompute it. Copy and keep in sync.
    to->m_pathArea = from->m_pathArea;

    to->m_points.clear();
    // Audit: reserve once instead of growing the point list one append at
    // a time on every undo snapshot copy.
    to->m_points.reserve(from->m_points.size());
    for (auto point : from->m_points) {
        to->m_points.append(point);
    }
}

bool AbstractPathTool::isValid() const
{
    return m_points.length() > 1;
}

bool AbstractPathTool::closeOnButtonPressed() const
{
    return false;
}

bool AbstractPathTool::isSelectable() const
{
    return true;
}

bool AbstractPathTool::showMousePreview() const
{
    return true;
}

QRect AbstractPathTool::mousePreviewRect(const CaptureContext& context) const
{
    QRect rect(0, 0, context.toolSize + 2, context.toolSize + 2);
    rect.moveCenter(context.mousePos);
    return rect;
}

QRect AbstractPathTool::boundingRect() const
{
    if (m_points.isEmpty()) {
        return {};
    }
    // Audit: maintained incrementally in addPoint()/move()/copyParams() so
    // this is O(1) instead of an O(n) rescan on every hit-test, hover and
    // repaint invalidation. Fall back to a rescan only if the cached area
    // is empty (e.g. a tool built points without going through addPoint).
    const QRect area = m_pathArea.isValid() ? m_pathArea : computePointArea();

    int offset =
      m_thickness <= 1 ? 1 : static_cast<int>(round(m_thickness * 0.7 + 0.5));
    return area.adjusted(-offset, -offset, offset, offset);
}

void AbstractPathTool::drawEnd(const QPoint& p)
{
    // Audit (review D3): the release point must survive thinning. A short
    // thick stroke whose only moves were thinned away would otherwise
    // stay at one point and fail isValid() (a lost annotation), and a
    // long stroke would end short of where the user lifted. Force-append
    // a distinct final point, bypassing the thinning rule.
    if (!m_points.isEmpty() && p != m_points.constLast()) {
        addFinalPoint(p);
    }
}

void AbstractPathTool::drawMove(const QPoint& p)
{
    addPoint(p);
}

void AbstractPathTool::onColorChanged(const QColor& c)
{
    m_color = c;
}

void AbstractPathTool::onSizeChanged(int size)
{
    m_thickness = size;
}

QRect AbstractPathTool::computePointArea() const
{
    if (m_points.isEmpty()) {
        return {};
    }
    int min_x = m_points.at(0).x();
    int min_y = m_points.at(0).y();
    int max_x = m_points.at(0).x();
    int max_y = m_points.at(0).y();
    for (const auto& point : m_points) {
        min_x = qMin(min_x, point.x());
        min_y = qMin(min_y, point.y());
        max_x = qMax(max_x, point.x());
        max_y = qMax(max_y, point.y());
    }
    return QRect(QPoint(min_x, min_y), QPoint(max_x, max_y));
}

void AbstractPathTool::addPoint(const QPoint& point)
{
    // Audit: digitizers can deliver up to 1000 Hz mouse moves; appending
    // every one made boundingRect()/move()/drawPolyline quadratic over a
    // long stroke. Thin points closer than half the pen width (min 1 px)
    // to the last kept point: at pen width >= 1 a sub-half-width step is
    // covered by the previous round cap, so the polyline is visually
    // unchanged while dense digitizer bursts collapse. The old
    // manhattanLength() < 1 on integer points matched only exact
    // duplicates, leaving the quadratic growth intact.
    if (!m_points.isEmpty()) {
        const int minStep = qMax(1, m_thickness / 2);
        const QPoint& last = m_points.constLast();
        const QPoint delta = point - last;
        if (delta.manhattanLength() < minStep) {
            return;
        }
    }
    if (m_pathArea.isNull() || m_points.isEmpty()) {
        m_pathArea.setTopLeft(point);
        m_pathArea.setBottomRight(point);
    } else {
        m_pathArea = m_pathArea.united(QRect(point.x(), point.y(), 1, 1));
    }
    m_points.append(point);
}

void AbstractPathTool::addFinalPoint(const QPoint& point)
{
    if (m_pathArea.isNull() || m_points.isEmpty()) {
        m_pathArea.setTopLeft(point);
        m_pathArea.setBottomRight(point);
    } else {
        m_pathArea = m_pathArea.united(QRect(point.x(), point.y(), 1, 1));
    }
    m_points.append(point);
}

void AbstractPathTool::move(const QPoint& mousePos)
{
    if (m_points.empty()) {
        return;
    }
    QPoint basePos = *pos();
    QPoint offset = mousePos - basePos;
    for (auto& m_point : m_points) {
        m_point += offset;
    }
    // Audit: the cached area was never translated, so it stayed stale
    // after a move (copyParams had the same hole). Keep it in sync.
    if (m_pathArea.isValid()) {
        m_pathArea.translate(offset);
    }
}

const QPoint* AbstractPathTool::pos()
{
    if (m_points.empty()) {
        m_pos = QPoint();
        return &m_pos;
    }
    // O(1) via the incrementally maintained area (same fix as
    // boundingRect): pos() used to rescan every point on every call.
    if (m_pathArea.isValid()) {
        m_pos = m_pathArea.topLeft();
        return &m_pos;
    }
    int x = m_points.at(0).x();
    int y = m_points.at(0).y();
    for (auto point : m_points) {
        if (point.x() < x) {
            x = point.x();
        }
        if (point.y() < y) {
            y = point.y();
        }
    }
    m_pos.setX(x);
    m_pos.setY(y);
    return &m_pos;
}
