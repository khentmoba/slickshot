// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "buttonhandler.h"
#include "utils/globalvalues.h"
#include "utils/themeutils.h"

#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QPoint>
#include <QScreen>

// ButtonHandler is a handler for every active button. It makes easier to
// manipulate the buttons as a unit.

ButtonHandler::ButtonHandler(const QVector<CaptureToolButton*>& v,
                             QObject* parent)
  : QObject(parent)
{
    init();
    setButtons(v);
}

ButtonHandler::ButtonHandler(QObject* parent)
  : QObject(parent)
{
    init();
}

void ButtonHandler::hide()
{
    if (m_toolbarBackdrop) {
        m_toolbarBackdrop->hide();
    }
    for (CaptureToolButton* b : m_vectorButtons) {
        if (!b->isHidden()) {
            b->hide();
        }
    }
}

void ButtonHandler::show()
{
    if (m_vectorButtons.isEmpty() || m_vectorButtons.first()->isVisible()) {
        return;
    }
    if (m_toolbarBackdrop) {
        m_toolbarBackdrop->setGeometry(m_toolbarRect);
        m_toolbarBackdrop->show();
        m_toolbarBackdrop->stackUnder(m_vectorButtons.first());
    }
    for (CaptureToolButton* b : m_vectorButtons) {
        b->animatedShow();
    }
}

bool ButtonHandler::isVisible() const
{
    bool ret = true;
    for (const CaptureToolButton* b : m_vectorButtons) {
        if (!b->isVisible()) {
            ret = false;
            break;
        }
    }
    return ret;
}

bool ButtonHandler::buttonsAreInside() const
{
    return m_buttonsAreInside;
}

size_t ButtonHandler::size() const
{
    return m_vectorButtons.size();
}

// updatePosition updates the position of the buttons as a modern floating
// toolbar docked right below (or above/inside) the selection area, respecting
// screen bounds.
void ButtonHandler::updatePosition(const QRect& selection)
{
    resetRegionTrack();
    const int vecLength = m_vectorButtons.size();
    if (vecLength == 0) {
        return;
    }
    // Copy of the selection area for internal modifications
    m_selection = intersectWithAreas(selection);
    updateBlockedSides();

    // Determine available screen bounds containing the selection
    QRect screenBounds;
    for (const QRect& rect : m_screenRegions) {
        if (rect.intersects(selection)) {
            screenBounds = screenBounds.united(rect);
        }
    }
    if (screenBounds.isEmpty() && !m_screenRegions.isEmpty()) {
        screenBounds = m_screenRegions.first();
    }

    const int buttonWidth = m_buttonBaseSize;
    const int buttonHeight = m_buttonBaseSize;
    const int gap = qMax(4, m_separator / 2);
    const int backdropPad = qMax(6, m_separator / 2 + 2);
    const int margin = backdropPad + 4;

    // Calculate how many buttons can fit in a horizontal toolbar row
    int maxAvailableWidth = screenBounds.isValid()
                              ? screenBounds.width() - (2 * margin)
                              : selection.width();
    int buttonsPerRow =
      qMax(1, (maxAvailableWidth + gap) / (buttonWidth + gap));
    if (buttonsPerRow > vecLength) {
        buttonsPerRow = vecLength;
    }

    int rows = (vecLength + buttonsPerRow - 1) / buttonsPerRow;
    int totalToolbarHeight = rows * buttonHeight + (rows - 1) * gap;

    // Check if toolbar fits below the selection
    int toolbarY;
    if (!m_blockedBotton &&
        (m_selection.bottom() + margin + totalToolbarHeight <=
         screenBounds.bottom())) {
        toolbarY = m_selection.bottom() + margin;
        m_buttonsAreInside = false;
    } else if (!m_blockedTop &&
               (m_selection.top() - margin - totalToolbarHeight >=
                screenBounds.top())) {
        // Place above selection
        toolbarY = m_selection.top() - margin - totalToolbarHeight;
        m_buttonsAreInside = false;
    } else {
        // Dock inside selection near the bottom
        toolbarY = m_selection.bottom() - margin - totalToolbarHeight;
        if (toolbarY < m_selection.top() + margin) {
            toolbarY = m_selection.top() + margin;
        }
        m_buttonsAreInside = true;
    }

    QRect buttonsBounds;
    int buttonIdx = 0;
    for (int r = 0; r < rows && buttonIdx < vecLength; ++r) {
        int countInRow = qMin(buttonsPerRow, vecLength - buttonIdx);
        int rowWidth = countInRow * buttonWidth + (countInRow - 1) * gap;

        // Center horizontally relative to selection center, then clamp to
        // screen bounds
        int startX = m_selection.center().x() - (rowWidth / 2);
        if (screenBounds.isValid()) {
            if (startX + rowWidth > screenBounds.right() - margin) {
                startX = screenBounds.right() - margin - rowWidth;
            }
            if (startX < screenBounds.left() + margin) {
                startX = screenBounds.left() + margin;
            }
        }

        int curY = toolbarY + r * (buttonHeight + gap);
        for (int i = 0; i < countInRow && buttonIdx < vecLength; ++i) {
            const int x = startX + i * (buttonWidth + gap);
            CaptureToolButton* btn = m_vectorButtons[buttonIdx++];
            btn->move(x, curY);
            buttonsBounds =
              buttonsBounds.united(QRect(x, curY, buttonWidth, buttonHeight));
        }
    }

    m_toolbarRect = buttonsBounds.adjusted(
      -backdropPad, -backdropPad, backdropPad, backdropPad);
    if (m_toolbarBackdrop) {
        m_toolbarBackdrop->setGeometry(m_toolbarRect);
    }
}

QRect ButtonHandler::intersectWithAreas(const QRect& rect)
{
    QRect res;
    for (const QRect& r : m_screenRegions) {
        QRect temp = rect.intersected(r);
        if (temp.height() * temp.width() > res.height() * res.width()) {
            res = temp;
        }
    }
    return res;
}

void ButtonHandler::init()
{
    m_separator = GlobalValues::buttonBaseSize() / 4;
}

void ButtonHandler::resetRegionTrack()
{
    m_buttonsAreInside = false;
}

void ButtonHandler::updateBlockedSides()
{
    QRegion screenRegion{};
    for (const QRect& rect : m_screenRegions) {
        screenRegion += rect;
    }

    const int EXTENSION = m_separator * 2 + m_buttonBaseSize;
    // Right
    QPoint pointA(m_selection.right() + EXTENSION, m_selection.bottom());
    QPoint pointB(pointA.x(), m_selection.top());
    m_blockedRight =
      !(screenRegion.contains(pointA) && screenRegion.contains(pointB));
    // Left
    pointA.setX(m_selection.left() - EXTENSION);
    pointB.setX(pointA.x());
    m_blockedLeft =
      !(screenRegion.contains(pointA) && screenRegion.contains(pointB));
    // Bottom
    pointA = QPoint(m_selection.left(), m_selection.bottom() + EXTENSION);
    pointB = QPoint(m_selection.right(), pointA.y());
    m_blockedBotton =
      !(screenRegion.contains(pointA) && screenRegion.contains(pointB));
    // Top
    pointA.setY(m_selection.top() - EXTENSION);
    pointB.setY(pointA.y());
    m_blockedTop =
      !(screenRegion.contains(pointA) && screenRegion.contains(pointB));
}

// setButtons redefines the buttons of the button handler
void ButtonHandler::setButtons(const QVector<CaptureToolButton*>& v)
{
    if (v.isEmpty()) {
        // Clear stale state instead of retaining the previous buttons and
        // backdrop when the button list becomes empty.
        m_vectorButtons.clear();
        m_buttonsAreInside = false;
        if (m_toolbarBackdrop) {
            m_toolbarBackdrop->hide();
        }
        return;
    }

    // The caller owns the buttons (CaptureWidget keeps them alive); only
    // replace the list, never delete widgets still referenced elsewhere.
    m_vectorButtons = v;
    m_buttonBaseSize = GlobalValues::buttonBaseSize();
    m_buttonExtendedSize = m_buttonBaseSize + m_separator;

    if (QWidget* parentWidget = v.first()->parentWidget()) {
        if (!m_toolbarBackdrop) {
            m_toolbarBackdrop = new QFrame(parentWidget);
            m_toolbarBackdrop->setObjectName(
              QStringLiteral("slickshotToolbar"));
            m_toolbarBackdrop->setAttribute(Qt::WA_NoMousePropagation);
            // Audit: padding clicks on the backdrop must fall through to
            // CaptureWidget so a selection drag can start there; only the
            // buttons themselves should consume mouse events.
            m_toolbarBackdrop->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto* shadow = new QGraphicsDropShadowEffect(m_toolbarBackdrop);
            shadow->setBlurRadius(16);
            shadow->setOffset(0, 4);
            shadow->setColor(QColor(0, 0, 0, 120));
            m_toolbarBackdrop->setGraphicsEffect(shadow);
            m_toolbarBackdrop->hide();
        }
        m_toolbarBackdrop->setStyleSheet(
          ThemeUtils::toolbarContainerStyleSheet());
        m_toolbarBackdrop->stackUnder(v.first());
    }
}

bool ButtonHandler::contains(const QPoint& p) const
{
    if (m_vectorButtons.isEmpty()) {
        return false;
    }
    if (m_toolbarRect.isValid()) {
        return m_toolbarRect.contains(p);
    }
    QRect bounds;
    for (const CaptureToolButton* b : m_vectorButtons) {
        bounds = bounds.united(b->geometry());
    }
    return bounds.adjusted(-m_separator, -m_separator, m_separator, m_separator)
      .contains(p);
}

void ButtonHandler::updateScreenRegions(const QVector<QRect>& rects)
{
    m_screenRegions = rects;
}

void ButtonHandler::updateScreenRegions(const QRect& rect)
{
    m_screenRegions = { rect };
}
