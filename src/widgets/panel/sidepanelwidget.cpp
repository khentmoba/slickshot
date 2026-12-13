// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "sidepanelwidget.h"
#include "utils/colorutils.h"
#include "utils/pathinfo.h"
#include "widgets/panel/colorgrabwidget.h"
#include "widgets/panel/utilitypanel.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#if defined(Q_OS_MACOS)
#include <QScreen>
#endif

SidePanelWidget::SidePanelWidget(QPixmap* p, QWidget* parent)
  : QWidget(parent)
  , m_layout(new QVBoxLayout(this))
  , m_pixmap(p)
{

    if (parent != nullptr) {
        parent->installEventFilter(this);
    }

    auto* colorLayout = new QGridLayout();

    // Create Active Tool Size
    auto* toolSizeHBox = new QHBoxLayout();
    auto* activeToolSizeText = new QLabel(tr("Active tool size: "));

    m_toolSizeSpin = new QSpinBox(this);
    m_toolSizeSpin->setRange(1, maxToolSize);
    m_toolSizeSpin->setSingleStep(1);
    m_toolSizeSpin->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    toolSizeHBox->addWidget(activeToolSizeText);
    toolSizeHBox->addWidget(m_toolSizeSpin);

    m_toolSizeSlider = new QSlider(Qt::Horizontal);
    m_toolSizeSlider->setRange(1, maxToolSize);
    m_toolSizeSlider->setValue(m_toolSize);
    m_toolSizeSlider->setMinimumWidth(minSliderWidth);
    m_toolSizeSlider->setFocusPolicy(Qt::NoFocus);

    colorLayout->addLayout(toolSizeHBox, 0, 0);
    colorLayout->addWidget(m_toolSizeSlider, 1, 0);

    // Create Active Color
    auto* colorHBox = new QHBoxLayout();
    auto* colorText = new QLabel(tr("Active Color: "));

    m_colorLabel = new QLabel();
    m_colorLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    colorHBox->addWidget(colorText);
    colorHBox->addWidget(m_colorLabel);
    colorLayout->addLayout(colorHBox, 2, 0);

    m_layout->addLayout(colorLayout);

    m_colorWheel = new color_widgets::ColorWheel(this);
    m_colorWheel->setColor(m_color);
    m_colorHex = new QLineEdit(this);
    m_colorHex->setAlignment(Qt::AlignCenter);

    QColor background = this->palette().window().color();
    bool isDark = ColorUtils::colorIsDark(background);
    QString modifier =
      isDark ? PathInfo::whiteIconPath() : PathInfo::blackIconPath();
    QIcon grabIcon(modifier + "colorize.svg");
    m_colorGrabButton = new QPushButton(grabIcon, tr("Grab Color"));
    m_colorGrabButton->setFocusPolicy(Qt::NoFocus);

    m_layout->addWidget(m_colorGrabButton);
    m_layout->addWidget(m_colorWheel);
    m_layout->addWidget(m_colorHex);

    QHBoxLayout* gridHBoxLayout = new QHBoxLayout();
    m_gridCheck = new QCheckBox(tr("Display grid"), this);
    m_gridCheck->setFocusPolicy(Qt::NoFocus);
    m_gridSizeSpin = new QSpinBox(this);
    m_gridSizeSpin->setRange(5, 50);
    m_gridSizeSpin->setSingleStep(5);
    m_gridSizeSpin->setValue(10);
    m_gridSizeSpin->setDisabled(true);
    m_gridSizeSpin->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    gridHBoxLayout->addWidget(m_gridCheck);
    gridHBoxLayout->addWidget(m_gridSizeSpin);
    m_layout->addLayout(gridHBoxLayout);

    m_colorHex->installEventFilter(this);
    m_toolSizeSpin->installEventFilter(this);
    m_gridSizeSpin->installEventFilter(this);
    if (auto* spinEdit = m_toolSizeSpin->findChild<QLineEdit*>()) {
        spinEdit->installEventFilter(this);
    }
    if (auto* spinEdit = m_gridSizeSpin->findChild<QLineEdit*>()) {
        spinEdit->installEventFilter(this);
    }

    // tool size sigslots
    connect(m_toolSizeSpin,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this,
            &SidePanelWidget::toolSizeChanged);
    connect(m_toolSizeSlider,
            &QSlider::valueChanged,
            this,
            &SidePanelWidget::toolSizeChanged);
    connect(this,
            &SidePanelWidget::toolSizeChanged,
            this,
            &SidePanelWidget::onToolSizeChanged);
    // color hex editor sigslots
    connect(m_colorHex, &QLineEdit::editingFinished, this, [=, this]() {
#if QT_VERSION < QT_VERSION_CHECK(6, 4, 0)
        if (!QColor::isValidColor(m_colorHex->text())) {
#else
        if (!QColor::isValidColorName(m_colorHex->text())) {
#endif
            m_colorHex->setText(m_color.name(QColor::HexRgb));
        } else {
            emit colorChanged(m_colorHex->text());
        }
    });
    connect(m_colorHex, &QLineEdit::returnPressed, this, [this]() {
        clearEditorFocus(true);
    });
    // color grab button sigslots
    connect(m_colorGrabButton,
            &QPushButton::pressed,
            this,
            &SidePanelWidget::startColorGrab);
    // color wheel sigslots
    //   re-emit ColorWheel::colorSelected as SidePanelWidget::colorChanged
    connect(m_colorWheel,
            &color_widgets::ColorWheel::colorSelected,
            this,
            &SidePanelWidget::colorChanged);
    // Grid feature
    connect(m_gridCheck, &QCheckBox::clicked, this, [=, this](bool b) {
        this->m_gridSizeSpin->setEnabled(b);
        emit this->displayGridChanged(b);
    });
    connect(m_gridSizeSpin,
            qOverload<int>(&QSpinBox::valueChanged),
            this,
            &SidePanelWidget::gridSizeChanged);
}

void SidePanelWidget::onColorChanged(const QColor& color)
{
    m_color = color;
    updateColorNoWheel(color);
    m_colorWheel->setColor(color);
}

void SidePanelWidget::onToolSizeChanged(int t)
{
    m_toolSize = qBound(1, t, maxToolSize);
    m_toolSizeSlider->setValue(m_toolSize);
    m_toolSizeSpin->setValue(m_toolSize);
}

SidePanelWidget::~SidePanelWidget()
{
    invalidateGrabberPixmap();
    if (m_colorGrabber) {
        m_colorGrabber->close();
    }
}

void SidePanelWidget::invalidateGrabberPixmap()
{
    if (m_colorGrabber) {
        m_colorGrabber->setPixmapPtr(nullptr);
    }
    // Audit D10: null our own pointer too, so the invalidation is complete
    // by construction (startColorGrab() dereferences it).
    m_pixmap = nullptr;
}

void SidePanelWidget::startColorGrab()
{
    // Audit D10: the grabber constructor throws on a null pixmap; after
    // teardown invalidation there is nothing to sample.
    if (m_pixmap == nullptr) {
        return;
    }
    if (m_colorGrabber) {
        m_colorGrabber->close();
    }
    m_revertColor = m_color;
    // Audit: parent the grabber to the panel (itself a capture child) so it
    // is destroyed with the capture instead of outliving it as an orphan
    // top-level event filter holding a dangling pixmap pointer. The
    // WA_DeleteOnClose attribute still handles normal close.
    m_colorGrabber = new ColorGrabWidget(m_pixmap, this);
    connect(m_colorGrabber,
            &ColorGrabWidget::colorUpdated,
            this,
            &SidePanelWidget::onTemporaryColorUpdated);
    connect(m_colorGrabber,
            &ColorGrabWidget::colorGrabbed,
            this,
            &SidePanelWidget::onColorGrabFinished);
    connect(m_colorGrabber,
            &ColorGrabWidget::grabAborted,
            this,
            &SidePanelWidget::onColorGrabAborted);

    emit hidePanel();
    m_colorGrabber->startGrabbing();
}

void SidePanelWidget::onColorGrabFinished(const QColor& color)
{
    finalizeGrab();
    if (color.isValid()) {
        m_color = color;
        emit colorChanged(m_color);
    }
}

void SidePanelWidget::onColorGrabAborted()
{
    finalizeGrab();
    // Restore color that was selected before we started grabbing
    onColorChanged(m_revertColor);
}

void SidePanelWidget::onTemporaryColorUpdated(const QColor& color)
{
    updateColorNoWheel(color);
}

void SidePanelWidget::finalizeGrab()
{
    emit showPanel();
}

void SidePanelWidget::updateColorNoWheel(const QColor& c)
{
    // Called on every mouse-move during color grabbing; skip the full
    // style re-polish and text set when the sampled color is unchanged
    // (slow movement inside one plateau pixel region). m_color is owned
    // by onColorChanged/onColorGrabFinished — onColorChanged assigns it
    // before calling us — so track the last color pushed to the widgets
    // separately.
    if (c == m_lastShownColor) {
        return;
    }
    m_lastShownColor = c;
    m_colorLabel->setStyleSheet(
      QStringLiteral("QLabel { background-color : %1; }").arg(c.name()));
    m_colorHex->setText(c.name(QColor::HexRgb));
}

void SidePanelWidget::clearEditorFocus(bool restoreParentFocus)
{
    m_colorHex->clearFocus();
    if (m_toolSizeSpin) {
        m_toolSizeSpin->clearFocus();
        if (auto* spinEdit = m_toolSizeSpin->findChild<QLineEdit*>()) {
            spinEdit->clearFocus();
        }
    }
    if (m_gridSizeSpin) {
        m_gridSizeSpin->clearFocus();
        if (auto* spinEdit = m_gridSizeSpin->findChild<QLineEdit*>()) {
            spinEdit->clearFocus();
        }
    }
    if (restoreParentFocus && window() && window()->isVisible()) {
        window()->setFocus(Qt::OtherFocusReason);
    }
}

bool SidePanelWidget::hasEditorFocus() const
{
    if (m_colorHex->hasFocus()) {
        return true;
    }
    if (m_toolSizeSpin && m_toolSizeSpin->hasFocus()) {
        return true;
    }
    if (m_gridSizeSpin && m_gridSizeSpin->hasFocus()) {
        return true;
    }
    return false;
}

bool SidePanelWidget::eventFilter(QObject* obj, QEvent* event)
{
    auto* watchedWidget = qobject_cast<QWidget*>(obj);
    const bool isChildEditor = watchedWidget != nullptr &&
                               watchedWidget != this &&
                               isAncestorOf(watchedWidget);

    if (isChildEditor) {
        if (event->type() == QEvent::ShortcutOverride) {
            auto* e = static_cast<QKeyEvent*>(event);
            if (e->key() == Qt::Key_Escape) {
                clearEditorFocus(true);
                e->accept();
                return true;
            }
            if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
                (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) ==
                  Qt::NoModifier) {
                e->accept();
                return true;
            }
            if (e->matches(QKeySequence::Copy)) {
                QLineEdit* le = qobject_cast<QLineEdit*>(obj);
                if (!le) {
                    if (auto* sb = qobject_cast<QAbstractSpinBox*>(obj)) {
                        le = sb->findChild<QLineEdit*>();
                    }
                }
                if (le && !le->hasSelectedText()) {
                    e->ignore();
                    return true;
                }
            }
        } else if (event->type() == QEvent::KeyPress) {
            auto* e = static_cast<QKeyEvent*>(event);
            if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
                (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) ==
                  Qt::NoModifier &&
                obj != m_colorHex) {
                QTimer::singleShot(
                  0, this, [this]() { clearEditorFocus(true); });
            }
        }
        return QWidget::eventFilter(obj, event);
    }

    if (event->type() == QEvent::ShortcutOverride) {
        // Override Escape shortcut from CaptureWidget
        auto* e = static_cast<QKeyEvent*>(event);
        if (e->key() == Qt::Key_Escape && hasEditorFocus()) {
            clearEditorFocus(true);
            e->accept();
            return true;
        }
    } else if (event->type() == QEvent::MouseButtonPress) {
        // Clicks outside of the panel editors
        clearEditorFocus(true);
    }
    return QWidget::eventFilter(obj, event);
}

void SidePanelWidget::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    clearEditorFocus(false);
}
