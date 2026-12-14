// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "selectionwidget.h"
#include "utils/confighandler.h"
#include "utils/globalvalues.h"
#include "widgets/capture/capturetoolbutton.h"

#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <utility>

#define MARGIN (m_THandle.width())

SelectionWidget::SelectionWidget(QColor c, QWidget* parent)
  : QWidget(parent)
  , m_color(std::move(c))
  , m_activeSide(NO_SIDE)
  , m_ignoreMouse(false)
  , m_aspectRatio(1)
  , m_moveStep(ConfigHandler().arrowMoveStep())
  , m_resizeStep(ConfigHandler().arrowResizeStep())
  , m_squareHandles(ConfigHandler().squareSelectionHandles())
{
    // prevents this widget from consuming CaptureToolButton mouse events
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // Keep the transparent overlay stationary. Moving a large child widget
    // otherwise invalidates its entire old and new footprint in the parent.
    // Audit: the header defaults parent to nullptr; guard the deref so a
    // parentless construction cannot crash in the constructor body. The
    // sole caller always passes the capture widget.
    if (parent != nullptr) {
        QWidget::setGeometry(parent->rect());
        parent->installEventFilter(this);
    }

    m_animation = new QPropertyAnimation(this, "selectionGeometry", this);
    m_animation->setEasingCurve(QEasingCurve::InOutQuad);
    m_animation->setDuration(200);
    connect(m_animation, &QPropertyAnimation::finished, this, [this]() {
        emit geometrySettled();
    });
    m_settleTimer.setSingleShot(true);
    connect(&m_settleTimer,
            &QTimer::timeout,
            this,
            &SelectionWidget::geometrySettled);

    int sideVal = GlobalValues::buttonBaseSize() * 0.6;
    int handleSide = sideVal / 2;
    const QRect areaRect(0, 0, sideVal, sideVal);

    const QRect handleRect(0, 0, handleSide, handleSide);
    m_TLHandle = m_TRHandle = m_BLHandle = m_BRHandle = m_LHandle = m_THandle =
      m_RHandle = m_BHandle = handleRect;
    m_TLArea = m_TRArea = m_BLArea = m_BRArea = areaRect;

    m_areaOffset = QPoint(-sideVal / 2, -sideVal / 2);
    m_handleOffset = QPoint(-handleSide / 2, -handleSide / 2);
}

/**
 * @brief Get the side where the mouse cursor is.
 * @param mousePos Mouse cursor position relative to the parent widget.
 */
SelectionWidget::SideType SelectionWidget::getMouseSide(
  const QPoint& mousePos) const
{
    if (!isVisible()) {
        return NO_SIDE;
    }
    QPoint localPos = mapFromParent(mousePos);
    if (m_TLArea.contains(localPos)) {
        return TOPLEFT_SIDE;
    } else if (m_TRArea.contains(localPos)) {
        return TOPRIGHT_SIDE;
    } else if (m_BLArea.contains(localPos)) {
        return BOTTOMLEFT_SIDE;
    } else if (m_BRArea.contains(localPos)) {
        return BOTTOMRIGHT_SIDE;
    } else if (m_LArea.contains(localPos)) {
        return LEFT_SIDE;
    } else if (m_TArea.contains(localPos)) {
        return TOP_SIDE;
    } else if (m_RArea.contains(localPos)) {
        return RIGHT_SIDE;
    } else if (m_BArea.contains(localPos)) {
        return BOTTOM_SIDE;
    } else if (selectionRect().contains(localPos)) {
        return CENTER;
    } else {
        return NO_SIDE;
    }
}

QVector<QRect> SelectionWidget::handlerAreas() const
{
    QVector<QRect> areas;
    areas << m_TLHandle << m_TRHandle << m_BLHandle << m_BRHandle << m_LHandle
          << m_THandle << m_RHandle << m_BHandle;
    return areas;
}

// helper function
SelectionWidget::SideType getProperSide(SelectionWidget::SideType side,
                                        const QRect& r)
{
    using SideType = SelectionWidget::SideType;
    int intSide = side;
    // Audit: only flip a pair when one of its bits is actually set.
    // Unconditional XOR sets BOTH bits on a side lacking the pair
    // (e.g. TOP_SIDE on a horizontal flip, or CENTER), producing an
    // invalid combined side.
    if (r.right() < r.left()) {
        if (intSide & SideType::LEFT_SIDE) {
            intSide &= ~SideType::LEFT_SIDE;
            intSide |= SideType::RIGHT_SIDE;
        } else if (intSide & SideType::RIGHT_SIDE) {
            intSide &= ~SideType::RIGHT_SIDE;
            intSide |= SideType::LEFT_SIDE;
        }
    }
    if (r.bottom() < r.top()) {
        if (intSide & SideType::TOP_SIDE) {
            intSide &= ~SideType::TOP_SIDE;
            intSide |= SideType::BOTTOM_SIDE;
        } else if (intSide & SideType::BOTTOM_SIDE) {
            intSide &= ~SideType::BOTTOM_SIDE;
            intSide |= SideType::TOP_SIDE;
        }
    }

    return (SideType)intSide;
}

void SelectionWidget::setIgnoreMouse(bool ignore)
{
    m_ignoreMouse = ignore;
    updateCursor();
}

/**
 * Set the cursor that will be active when the mouse is inside the selection and
 * the mouse is not clicked.
 */
void SelectionWidget::setIdleCentralCursor(const QCursor& cursor)
{
    m_idleCentralCursor = cursor;
}

void SelectionWidget::setGeometryAnimated(const QRect& r)
{
    if (isVisible()) {
        m_animation->setStartValue(geometry());
        m_animation->setEndValue(r);
        m_animation->start();
    }
}

void SelectionWidget::setGeometry(const QRect& r)
{
    if (m_selectionGeometry == r) {
        return;
    }
    const QRect oldGeometry = m_selectionGeometry;
    m_selectionGeometry = r;
    updateAreas();
    // Repaint the union of the old/new borders with plain rects instead
    // of building/subtracting a QRegion twice per mouse-move: the border
    // band is the outer rect minus the inner rect, so the union of the
    // two outer rects with the paintRegion margin covers both. (The
    // parent further clips to its own union; over-invalidation is
    // limited to the margin band around the selection.)
    if (!oldGeometry.isEmpty() || !r.isEmpty()) {
        const int margin = MARGIN + 2;
        const QRect repaint = (oldGeometry.isEmpty() ? r : oldGeometry)
                                .united(r.isEmpty() ? oldGeometry : r)
                                .adjusted(-margin, -margin, margin, margin);
        update(repaint);
    }
    updateCursor();
    if (isVisible()) {
        emit geometryChanged();
    }
}

QRect SelectionWidget::geometry() const
{
    return m_selectionGeometry;
}

QRect SelectionWidget::fullGeometry() const
{
    return m_selectionGeometry + QMargins(MARGIN, MARGIN, MARGIN, MARGIN);
}

QRect SelectionWidget::selectionRect() const
{
    return m_selectionGeometry;
}

QRegion SelectionWidget::paintRegion() const
{
    if (m_selectionGeometry.isEmpty()) {
        return {};
    }
    // Includes antialiased handle edges without invalidating the interior.
    const int margin = MARGIN + 2;
    return QRegion(
             m_selectionGeometry.adjusted(-margin, -margin, margin, margin))
      .subtracted(
        m_selectionGeometry.adjusted(margin, margin, -margin, -margin));
}

bool SelectionWidget::eventFilter(QObject* obj, QEvent* event)
{
    if (parentWidget() != nullptr && obj == parentWidget() &&
        event->type() == QEvent::Resize) {
        QWidget::setGeometry(parentWidget()->rect());
    }
    if (m_ignoreMouse && dynamic_cast<QMouseEvent*>(event)) {
        m_activeSide = NO_SIDE;
        unsetCursor();
    } else if (event->type() == QEvent::MouseButtonRelease) {
        parentMouseReleaseEvent(static_cast<QMouseEvent*>(event));
    } else if (event->type() == QEvent::MouseButtonPress) {
        parentMousePressEvent(static_cast<QMouseEvent*>(event));
    } else if (event->type() == QEvent::MouseMove) {
        parentMouseMoveEvent(static_cast<QMouseEvent*>(event));
    }
    return false;
}

void SelectionWidget::parentMousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) {
        return;
    }

    m_dragStartPos = e->pos();
    m_activeSide = getMouseSide(e->pos());
    if ((float)geometry().height() > 0 && (float)geometry().width() > 0) {
        m_aspectRatio = (float)geometry().width() / (float)geometry().height();
        m_aspectEstablished = true;
    } else {
        // Press on an empty/stale selection: no ratio yet. The first
        // establishing move seeds one from the live rect (see below).
        m_aspectEstablished = false;
    }
}

void SelectionWidget::parentMouseReleaseEvent(QMouseEvent* e)
{
    // released outside of the selection area
    if (!getMouseSide(e->pos())) {
        hide();
    }

    m_activeSide = NO_SIDE;
    updateCursor();
    emit geometrySettled();
}

void SelectionWidget::parentMouseMoveEvent(QMouseEvent* e)
{
    updateCursor(e->pos());

    if (e->buttons() != Qt::LeftButton) {
        return;
    }

    SideType mouseSide = m_activeSide;
    if (!m_activeSide) {
        mouseSide = getMouseSide(e->pos());
    }

    QPoint pos;

    if (!isVisible() || !mouseSide) {
        show();
        m_activeSide = TOPLEFT_SIDE;
        pos = m_dragStartPos;
        // A fresh selection starts empty, so the press captured no ratio
        // (m_aspectRatio still holds the constructor default or the
        // previous selection's). Seed it here: while the user is drawing
        // the first rect we lock to the drag-so-far aspect, not a stale
        // one. It refreshes below on every establishing move.
        m_aspectEstablished = false;
        setGeometry({ pos, pos });
    } else {
        pos = e->pos();
    }

    auto geom = geometry();
    bool symmetryMod = qApp->keyboardModifiers() & Qt::ShiftModifier;
    bool preserveAspect = qApp->keyboardModifiers() & Qt::ControlModifier;

    QPoint newTopLeft = geom.topLeft(), newBottomRight = geom.bottomRight();
    int oldLeft = newTopLeft.rx(), oldRight = newBottomRight.rx(),
        oldTop = newTopLeft.ry(), oldBottom = newBottomRight.ry();
    int &newLeft = newTopLeft.rx(), &newRight = newBottomRight.rx(),
        &newTop = newTopLeft.ry(), &newBottom = newBottomRight.ry();
    // Aspect-preserving math divides by the dragged edge distance; guard
    // every denominator so dragging exactly onto the opposite edge does not
    // produce inf -> (int) casts (UB). A zero denominator falls through to
    // the plain assignment.
    //
    // A brand-new selection has no established ratio yet (the press saw an
    // empty rect), so the first Ctrl+drag would lock to the stale
    // constructor/previous ratio. Establish it from the first non-empty
    // drag rect and refresh it while it is still being established --
    // once the user releases, the press captures a real ratio and the
    // lock is stable from then on.
    if (preserveAspect && !m_aspectEstablished &&
        qApp->keyboardModifiers() & Qt::ShiftModifier) {
        // Shift+Ctrl on a fresh drag: the user is still shaping the rect
        // that will define the ratio. Keep refreshing from the live rect
        // until Ctrl is released (then the last live ratio is kept).
        const QRect live = geom;
        if (live.width() > 0 && live.height() > 0) {
            m_aspectRatio = (float)live.width() / (float)live.height();
        }
    } else if (preserveAspect && !m_aspectEstablished) {
        const QRect live = geom;
        if (live.width() > 0 && live.height() > 0) {
            m_aspectRatio = (float)live.width() / (float)live.height();
            m_aspectEstablished = true;
        }
    }
    const bool aspectUsable = m_aspectEstablished && m_aspectRatio > 0.0f &&
                              std::isfinite(m_aspectRatio);
    auto aspectLocked = [&](bool ok) {
        return preserveAspect && aspectUsable && ok;
    };

    switch (mouseSide) {
        case TOPLEFT_SIDE:
            if (m_activeSide) {
                if (aspectLocked(oldBottom - pos.y() != 0)) {
                    if ((float)(oldRight - pos.x()) /
                          (float)(oldBottom - pos.y()) >
                        m_aspectRatio) {
                        /* width longer than expected width, hence increase
                         * height to compensate for the aspect ratio */
                        newLeft = pos.x();
                        newTop =
                          oldBottom -
                          (int)(((float)(oldRight - pos.x())) / m_aspectRatio);
                    } else {
                        /* height longer than expected height, hence increase
                         * width to compensate for the aspect ratio */
                        newTop = pos.y();
                        newLeft =
                          oldRight -
                          (int)(((float)(oldBottom - pos.y())) * m_aspectRatio);
                    }
                } else {
                    newTopLeft = pos;
                }
            }
            break;
        case BOTTOMRIGHT_SIDE:
            if (m_activeSide) {
                if (aspectLocked(pos.y() - oldTop != 0)) {
                    if ((float)(pos.x() - oldLeft) / (float)(pos.y() - oldTop) >
                        m_aspectRatio) {
                        newRight = pos.x();
                        newBottom =
                          oldTop +
                          (int)(((float)(pos.x() - oldLeft)) / m_aspectRatio);
                    } else {
                        newBottom = pos.y();
                        newRight = oldLeft + (int)(((float)(pos.y() - oldTop)) *
                                                   m_aspectRatio);
                    }
                } else {
                    newBottomRight = pos;
                }
            }
            break;
        case TOPRIGHT_SIDE:
            if (m_activeSide) {
                if (aspectLocked(oldBottom - pos.y() != 0)) {
                    if ((float)(pos.x() - oldLeft) /
                          (float)(oldBottom - pos.y()) >
                        m_aspectRatio) {
                        newRight = pos.x();
                        newTop =
                          oldBottom -
                          (int)(((float)(pos.x() - oldLeft)) / m_aspectRatio);
                    } else {
                        newTop = pos.y();
                        newRight =
                          oldLeft +
                          (int)(((float)(oldBottom - pos.y())) * m_aspectRatio);
                    }
                } else {
                    newTop = pos.y();
                    newRight = pos.x();
                }
            }
            break;
        case BOTTOMLEFT_SIDE:
            if (m_activeSide) {
                if (aspectLocked(pos.y() - oldTop != 0)) {
                    if ((float)(oldRight - pos.x()) /
                          (float)(pos.y() - oldTop) >
                        m_aspectRatio) {
                        newLeft = pos.x();
                        newBottom =
                          oldTop +
                          (int)(((float)(oldRight - pos.x())) / m_aspectRatio);
                    } else {
                        newBottom = pos.y();
                        newLeft = oldRight - (int)(((float)(pos.y() - oldTop)) *
                                                   m_aspectRatio);
                    }
                } else {
                    newBottom = pos.y();
                    newLeft = pos.x();
                }
            }
            break;
        case LEFT_SIDE:
            if (m_activeSide) {
                newLeft = pos.x();
                if (aspectLocked(m_aspectRatio > 0.0f)) {
                    /* By default bottom edge moves when dragging sides, this
                     * behavior feels natural */
                    newBottom = oldTop + (int)(((float)(oldRight - pos.x())) /
                                               m_aspectRatio);
                }
            }
            break;
        case RIGHT_SIDE:
            if (m_activeSide) {
                newRight = pos.x();
                if (aspectLocked(m_aspectRatio > 0.0f)) {
                    newBottom = oldTop + (int)(((float)(pos.x() - oldLeft)) /
                                               m_aspectRatio);
                }
            }
            break;
        case TOP_SIDE:
            if (m_activeSide) {
                newTop = pos.y();
                if (aspectLocked(m_aspectRatio > 0.0f)) {
                    /* By default right edge moves when dragging sides, this
                     * behavior feels natural */
                    newRight =
                      oldLeft +
                      (int)(((float)(oldBottom - pos.y()) * m_aspectRatio));
                }
            }
            break;
        case BOTTOM_SIDE:
            if (m_activeSide) {
                newBottom = pos.y();
                if (aspectLocked(m_aspectRatio > 0.0f)) {
                    newRight =
                      oldLeft +
                      (int)(((float)(pos.y() - oldTop) * m_aspectRatio));
                }
            }
            break;
        default:
            if (m_activeSide) {
                setGeometry(geom.translated(pos - m_dragStartPos));
                m_dragStartPos = pos;
                /* do nothing special in case of preserveAspect */
            }
            return;
    }
    // finalize geometry change
    if (m_activeSide) {
        if (symmetryMod) {
            QPoint deltaTopLeft = newTopLeft - geom.topLeft();
            QPoint deltaBottomRight = newBottomRight - geom.bottomRight();
            newTopLeft = geom.topLeft() + deltaTopLeft - deltaBottomRight;
            newBottomRight =
              geom.bottomRight() + deltaBottomRight - deltaTopLeft;
        }
        geom = { newTopLeft, newBottomRight };
        setGeometry(geom.normalized());
        m_activeSide = getProperSide(m_activeSide, geom);
    }
    m_dragStartPos = e->pos();
}

void SelectionWidget::paintEvent(QPaintEvent*)
{
    if (m_selectionGeometry.isEmpty()) {
        return;
    }
    QPainter p(this);
    if (!p.isActive()) {
        return;
    }

    // Keep AA off for crisp 1px integer pixel alignment without blur
    p.setRenderHint(QPainter::Antialiasing, false);

    // High-contrast dual stroke: outer dark boundary ensures clear definition
    // on bright screen content, inner accent stroke pops on dark content
    p.setPen(QPen(QColor(0, 0, 0, 180), 1));
    p.drawRect(selectionRect() + QMargins(0, 0, -1, -1));

    p.setPen(QPen(m_color, 1));
    p.drawRect(selectionRect().adjusted(1, 1, -2, -2));

    p.setRenderHint(QPainter::Antialiasing, !m_squareHandles);
    for (auto rectangle : handlerAreas()) {
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(m_color);
        if (m_squareHandles) {
            p.drawRect(rectangle);
        } else {
            p.drawEllipse(rectangle);
        }
    }
}

void SelectionWidget::showEvent(QShowEvent*)
{
    emit visibilityChanged();
}

void SelectionWidget::hideEvent(QHideEvent*)
{
    emit visibilityChanged();
}

void SelectionWidget::updateColor(const QColor& c)
{
    m_color = c;
    update(paintRegion());
}

void SelectionWidget::moveLeft()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    moveByKeyboard(-acceleratedStep(m_moveStep, 1), 0);
}

void SelectionWidget::moveRight()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    moveByKeyboard(acceleratedStep(m_moveStep, 2), 0);
}

void SelectionWidget::moveUp()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    moveByKeyboard(0, -acceleratedStep(m_moveStep, 3));
}

void SelectionWidget::moveDown()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    moveByKeyboard(0, acceleratedStep(m_moveStep, 4));
}

void SelectionWidget::resizeLeft()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 5);
    QRect r = geometry();
    r.setWidth(std::max(1, r.width() - step));
    setGeometryByKeyboard(r);
}

void SelectionWidget::resizeRight()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 6);
    setGeometryByKeyboard(geometry().adjusted(0, 0, step, 0));
}

void SelectionWidget::resizeUp()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 7);
    QRect r = geometry();
    r.setHeight(std::max(1, r.height() - step));
    setGeometryByKeyboard(r);
}

void SelectionWidget::resizeDown()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 8);
    setGeometryByKeyboard(geometry().adjusted(0, 0, 0, step));
}

void SelectionWidget::symResizeLeft()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 9);
    const QRect g = geometry();
    if (g.width() - 2 * step >= 1) {
        setGeometryByKeyboard(g.adjusted(step, 0, -step, 0));
    } else {
        setGeometryByKeyboard(QRect(g.center().x(), g.top(), 1, g.height()));
    }
}

void SelectionWidget::symResizeRight()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 10);
    const QRect g = geometry();
    // Symmetric shrink past the center must collapse at the center, like
    // symResizeLeft/Down -- adjusted() alone inverts the rect and
    // setGeometryByKeyboard() would pin it to 1x1 at the origin.
    if (g.width() - 2 * step >= 1) {
        setGeometryByKeyboard(g.adjusted(-step, 0, step, 0));
    } else {
        setGeometryByKeyboard(QRect(g.center().x(), g.top(), 1, g.height()));
    }
}

void SelectionWidget::symResizeUp()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 11);
    const QRect g = geometry();
    if (g.height() - 2 * step >= 1) {
        setGeometryByKeyboard(g.adjusted(0, -step, 0, step));
    } else {
        setGeometryByKeyboard(QRect(g.left(), g.center().y(), g.width(), 1));
    }
}

void SelectionWidget::symResizeDown()
{
    if (ensureVisibleForKeyboard()) {
        return;
    }
    const int step = acceleratedStep(m_resizeStep, 12);
    const QRect g = geometry();
    if (g.height() - 2 * step >= 1) {
        setGeometryByKeyboard(g.adjusted(0, step, 0, -step));
    } else {
        setGeometryByKeyboard(QRect(g.left(), g.center().y(), g.width(), 1));
    }
}

void SelectionWidget::updateAreas()
{
    QRect r = selectionRect();
    m_TLArea.moveTo(r.topLeft() + m_areaOffset);
    m_TRArea.moveTo(r.topRight() + m_areaOffset);
    m_BLArea.moveTo(r.bottomLeft() + m_areaOffset);
    m_BRArea.moveTo(r.bottomRight() + m_areaOffset);

    m_LArea = QRect(m_TLArea.bottomLeft(), m_BLArea.topRight());
    m_TArea = QRect(m_TLArea.topRight(), m_TRArea.bottomLeft());
    m_RArea = QRect(m_TRArea.bottomLeft(), m_BRArea.topRight());
    m_BArea = QRect(m_BLArea.topRight(), m_BRArea.bottomLeft());

    m_TLHandle.moveTo(m_TLArea.center() + m_handleOffset);
    m_BLHandle.moveTo(m_BLArea.center() + m_handleOffset);
    m_TRHandle.moveTo(m_TRArea.center() + m_handleOffset);
    m_BRHandle.moveTo(m_BRArea.center() + m_handleOffset);
    m_LHandle.moveTo(m_LArea.center() + m_handleOffset);
    m_THandle.moveTo(m_TArea.center() + m_handleOffset);
    m_RHandle.moveTo(m_RArea.center() + m_handleOffset);
    m_BHandle.moveTo(m_BArea.center() + m_handleOffset);
}

void SelectionWidget::updateCursor()
{
    if (!parentWidget()) {
        return;
    }
    updateCursor(parentWidget()->mapFromGlobal(QCursor::pos()));
}

void SelectionWidget::updateCursor(const QPoint& localPos)
{
    SideType mouseSide = m_activeSide;
    if (!m_activeSide) {
        mouseSide = getMouseSide(localPos);
    }

    const auto applyCursor = [this](const QCursor& wanted) {
        // updateCursor() runs per mouse-move; re-applying the same cursor
        // is pure overhead (a QCursor is constructed and re-set to the
        // window manager every time). Compare the full QCursor, not just
        // shape, so a same-shape pixmap replacement is not skipped.
        if (!(cursor() == wanted)) {
            setCursor(wanted);
        }
    };

    switch (mouseSide) {
        case TOPLEFT_SIDE:
            applyCursor(Qt::SizeFDiagCursor);
            break;
        case BOTTOMRIGHT_SIDE:
            applyCursor(Qt::SizeFDiagCursor);
            break;
        case TOPRIGHT_SIDE:
            applyCursor(Qt::SizeBDiagCursor);
            break;
        case BOTTOMLEFT_SIDE:
            applyCursor(Qt::SizeBDiagCursor);
            break;
        case LEFT_SIDE:
            applyCursor(Qt::SizeHorCursor);
            break;
        case RIGHT_SIDE:
            applyCursor(Qt::SizeHorCursor);
            break;
        case TOP_SIDE:
            applyCursor(Qt::SizeVerCursor);
            break;
        case BOTTOM_SIDE:
            applyCursor(Qt::SizeVerCursor);
            break;
        default:
            if (m_activeSide) {
                applyCursor(Qt::ClosedHandCursor);
            } else {
                applyCursor(m_idleCentralCursor);
                return;
            }
            break;
    }
}

bool SelectionWidget::ensureVisibleForKeyboard()
{
    if (!isHidden() || !parentWidget()) {
        return false;
    }
    const QRect bounds = parentWidget()->rect();
    if (bounds.isEmpty()) {
        return false;
    }
    QRect initialRect = geometry().intersected(bounds);
    if (initialRect.isEmpty()) {
        const int initialWidth =
          std::min(bounds.width(), std::max(100, bounds.width() / 4));
        const int initialHeight =
          std::min(bounds.height(), std::max(100, bounds.height() / 4));
        initialRect = QRect(0, 0, initialWidth, initialHeight);
        initialRect.moveCenter(bounds.center());
    }
    show();
    setGeometryByKeyboard(initialRect);
    return true;
}

int SelectionWidget::acceleratedStep(int baseStep, int actionId)
{
    constexpr qint64 kRepeatWindowMs = 150;
    if (m_lastKeyboardAction == actionId && m_keyboardRepeatTimer.isValid() &&
        m_keyboardRepeatTimer.elapsed() <= kRepeatWindowMs) {
        ++m_keyboardRepeatCount;
    } else {
        m_lastKeyboardAction = actionId;
        m_keyboardRepeatCount = 0;
    }
    m_keyboardRepeatTimer.restart();

    int multiplier = 1;
    if (m_keyboardRepeatCount >= 18) {
        multiplier = 16;
    } else if (m_keyboardRepeatCount >= 12) {
        multiplier = 8;
    } else if (m_keyboardRepeatCount >= 7) {
        multiplier = 4;
    } else if (m_keyboardRepeatCount >= 3) {
        multiplier = 2;
    }
    return std::min(baseStep * multiplier, std::max(baseStep * 16, 32));
}

void SelectionWidget::moveByKeyboard(int dx, int dy)
{
    if (!parentWidget()) {
        return;
    }
    const QRect bounds = parentWidget()->rect();
    QRect r = geometry().translated(dx, dy);
    if (r.width() <= bounds.width()) {
        if (r.left() < bounds.left()) {
            r.moveLeft(bounds.left());
        } else if (r.right() > bounds.right()) {
            r.moveRight(bounds.right());
        }
    }
    if (r.height() <= bounds.height()) {
        if (r.top() < bounds.top()) {
            r.moveTop(bounds.top());
        } else if (r.bottom() > bounds.bottom()) {
            r.moveBottom(bounds.bottom());
        }
    }
    setGeometryByKeyboard(r);
}

void SelectionWidget::setGeometryByKeyboard(const QRect& r)
{
    if (!parentWidget()) {
        return;
    }
    QRect rectangle = r.intersected(parentWidget()->rect());
    if (rectangle.width() <= 0) {
        rectangle.setWidth(1);
    }
    if (rectangle.height() <= 0) {
        rectangle.setHeight(1);
    }
    setGeometry(rectangle);
    m_settleTimer.start(400);
}
