// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "texttool.h"
#include "tools/text/textconfig.h"
#include "tools/text/textwidget.h"
#include "utils/confighandler.h"

#define BASE_POINT_SIZE 8
#define MAX_INFO_LENGTH 24

namespace {
// Audit D3: one namespace-scope flag shared by ctor and copy().
thread_local bool s_skipConfigReads = false;
} // namespace

TextTool::TextTool(QObject* parent)
  : CaptureTool(parent)
  , m_size(1)
{
    // Audit P7: read each setting once through the singleton instead of a
    // fresh temporary ConfigHandler/QSettings on the activation path.
    // Audit: copy() latches font/shadow via copyParams(); skip the reads
    // on the undo-snapshot path (see copy()).
    if (!s_skipConfigReads) {
        ConfigHandler* config = ConfigHandler::getInstance();
        const QString fontFamily = config->fontFamily();
        if (!fontFamily.isEmpty()) {
            m_font.setFamily(fontFamily);
        }
        m_shadow = config->drawTextShadow();
    }
    m_alignment = Qt::AlignLeft;
}

TextTool::~TextTool()
{
    closeEditor();
}

void TextTool::copyParams(const TextTool* from, TextTool* to)
{
    CaptureTool::copyParams(from, to);
    to->m_font = from->m_font;
    to->m_alignment = from->m_alignment;
    to->m_shadow = from->m_shadow;
    to->m_text = from->m_text;
    to->m_size = from->m_size;
    to->m_color = from->m_color;
    to->m_textArea = from->m_textArea;
    to->m_currentPos = from->m_currentPos;
    // Copy the edit baseline too, otherwise a copied tool compares against an
    // empty string and always reports itself changed.
    to->m_textOld = from->m_textOld;
}

bool TextTool::isValid() const
{
    return !m_text.isEmpty();
}

bool TextTool::closeOnButtonPressed() const
{
    return false;
}

bool TextTool::isSelectable() const
{
    return true;
}

bool TextTool::showMousePreview() const
{
    return false;
}

QRect TextTool::boundingRect() const
{
    // process() paints on baseRect = m_textArea grown by the 5px margins,
    // plus shadow offsets up to font.pointSize()/10 beyond that. The
    // compositor skips a tool whose raw bounds miss the dirty clip and
    // restores the erased halo from the clean plate, so the reported
    // bounds must cover everything process() can paint.
    if (m_textArea.isEmpty()) {
        return {};
    }
    const int val = 5;
    const int shadowOffset = m_shadow ? qMax(1, m_font.pointSize() / 10) : 0;
    const int pad = val + shadowOffset;
    return m_textArea.adjusted(-pad, -pad, pad, pad);
}

QIcon TextTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "text.svg");
}

QString TextTool::name() const
{
    return tr("Text");
}

QString TextTool::info()
{
    if (m_text.length() > 0) {
        m_tempString = QString("%1 - %2").arg(name(), m_text.trimmed());
        m_tempString = m_tempString.split("\n").at(0);
        if (m_tempString.length() > MAX_INFO_LENGTH) {
            m_tempString.truncate(MAX_INFO_LENGTH);
            m_tempString += "…";
        }
        return m_tempString;
    }
    return name();
}

CaptureTool::Type TextTool::type() const
{
    return CaptureTool::TYPE_TEXT;
}

QString TextTool::description() const
{
    return tr("Add text to your capture");
}

QWidget* TextTool::widget()
{
    closeEditor();
    m_widget = new TextWidget();
    m_widget->setTextColor(m_color);
    m_font.setPointSize(m_size + BASE_POINT_SIZE);
    // Audit D10: every other font mutator refreshes the cached area;
    // widget() must too, or process() reads a stale size under the new
    // caching until the next text/size change.
    refreshTextArea();
    m_widget->setFont(m_font);
    m_widget->setAlignment(m_alignment);
    m_widget->setShadow(m_shadow);
    m_widget->setText(m_text);
    m_widget->selectAll();
    connect(m_widget, &TextWidget::textUpdated, this, &TextTool::updateText);
    connect(
      m_widget,
      &TextWidget::editingFinished,
      this,
      [this]() { emit requestAction(REQ_COMMIT_CURRENT_TOOL); },
      Qt::QueuedConnection);
    return m_widget;
}

void TextTool::closeEditor()
{
    if (!m_widget.isNull()) {
        m_widget->hide();
        delete m_widget;
        m_widget = nullptr;
    }
    if (!m_confW.isNull()) {
        m_confW->hide();
        delete m_confW;
        m_confW = nullptr;
    }
}

QWidget* TextTool::configurationWidget()
{
    // Reuse the existing config widget when one is alive: UtilityPanel
    // deleteLater()s the adopted widget on switch/clear, and rebuilding
    // the whole subtree per tool toggle churned allocations on the
    // interaction path. Values are re-seeded from the tool below, so the
    // reused widget always reflects current state. (A widget already
    // scheduled for deletion is guarded by QPointer going null; the
    // panel clears its own pointer synchronously.)
    if (!m_confW.isNull()) {
        m_confW->setFontFamily(m_font.family());
        m_confW->setItalic(m_font.italic());
        m_confW->setUnderline(m_font.underline());
        m_confW->setStrikeOut(m_font.strikeOut());
        m_confW->setWeight(m_font.weight());
        m_confW->setShadow(m_shadow);
        m_confW->setTextAlignment(m_alignment);
        return m_confW;
    }
    m_confW = new TextConfig();
    connect(
      m_confW, &TextConfig::fontFamilyChanged, this, &TextTool::updateFamily);
    connect(m_confW,
            &TextConfig::fontItalicChanged,
            this,
            &TextTool::updateFontItalic);
    connect(m_confW,
            &TextConfig::fontStrikeOutChanged,
            this,
            &TextTool::updateFontStrikeOut);
    connect(m_confW,
            &TextConfig::fontUnderlineChanged,
            this,
            &TextTool::updateFontUnderline);
    connect(m_confW,
            &TextConfig::fontWeightChanged,
            this,
            &TextTool::updateFontWeight);
    connect(m_confW,
            &TextConfig::fontShadowChanged,
            this,
            &TextTool::updateFontShadow);

    connect(
      m_confW, &TextConfig::alignmentChanged, this, &TextTool::updateAlignment);

    m_confW->setFontFamily(m_font.family());
    m_confW->setItalic(m_font.italic());
    m_confW->setUnderline(m_font.underline());
    m_confW->setStrikeOut(m_font.strikeOut());
    m_confW->setWeight(m_font.weight());
    m_confW->setShadow(m_shadow);
    m_confW->setTextAlignment(m_alignment);
    return m_confW;
}

CaptureTool* TextTool::copy(QObject* parent)
{
    const bool prev = s_skipConfigReads;
    s_skipConfigReads = true;
    auto* textTool = new TextTool(parent);
    s_skipConfigReads = prev;
    // Do not wire the source's live config widget to the copy: undo snapshots
    // must stay frozen while the user keeps editing the live tool. A copy
    // builds its own configurationWidget() on demand when it needs one.
    copyParams(this, textTool);
    return textTool;
}

void TextTool::process(QPainter& painter, const QPixmap& pixmap)
{
    Q_UNUSED(pixmap)
    if (m_text.isEmpty()) {
        return;
    }
    const int val = 5;
    QFont orig_font = painter.font();
    QPen orig_pen = painter.pen();
    // Audit: measure once per text/font change (refreshTextArea), not on
    // every paint/recompose; process() reads the cached m_textArea size.
    // draw text
    if (!editMode()) {
        painter.setFont(m_font);
        const QRect baseRect = m_textArea + QMargins(-val, -val, val, val);
        if (m_shadow) {
            const int shadowOffset = qMax(1, m_font.pointSize() / 10);

            // Light halo to ensure legibility on dark or mid-grey backgrounds.
            painter.setPen(QColor(255, 255, 255, 180));
            painter.drawText(baseRect.translated(-shadowOffset, -shadowOffset),
                             m_alignment,
                             m_text);
            painter.drawText(
              baseRect.translated(-shadowOffset, 0), m_alignment, m_text);
            painter.drawText(
              baseRect.translated(0, -shadowOffset), m_alignment, m_text);

            // Dark drop shadow to ensure legibility on light backgrounds.
            painter.setPen(QColor(0, 0, 0, 180));
            painter.drawText(baseRect.translated(shadowOffset, shadowOffset),
                             m_alignment,
                             m_text);
            // Audit: the two axis-aligned halo passes at (shadowOffset, 0)
            // and (0, shadowOffset) duplicated the diagonal corners;
            // two passes (light + dark) keep the legibility halo.
        }
        painter.setPen(m_color);
        painter.drawText(baseRect, m_alignment, m_text);
    }
    painter.setFont(orig_font);
    painter.setPen(orig_pen);

    if (m_widget != nullptr) {
        m_widget->setAlignment(m_alignment);
    }
}

void TextTool::drawObjectSelection(QPainter& painter)
{
    if (m_text.isEmpty()) {
        return;
    }
    drawObjectSelectionRect(painter, boundingRect());
}

void TextTool::paintMousePreview(QPainter& painter,
                                 const CaptureContext& context)
{
    Q_UNUSED(painter)
    Q_UNUSED(context)
}

void TextTool::drawEnd(const QPoint& point)
{
    m_textArea.moveTo(point);
}

void TextTool::drawMove(const QPoint& point)
{
    if (m_widget != nullptr) {
        m_widget->move(point);
    }
    m_textArea.moveTo(point);
}

void TextTool::drawStart(const CaptureContext& context)
{
    m_color = context.color;
    m_size = context.toolSize;
    refreshTextArea();
    // Keep the text area anchored where the click happened from the very
    // start. It used to stay at (0, 0) until drawEnd(), so the first paint and
    // the selection box could be placed at the top-left corner of the screen.
    m_textArea.moveTo(context.mousePos);
    emit requestAction(REQ_ADD_CHILD_WIDGET);
}

void TextTool::pressed(CaptureContext& context)
{
    Q_UNUSED(context)
}

void TextTool::onColorChanged(const QColor& color)
{
    m_color = color;
    if (m_widget != nullptr) {
        m_widget->setTextColor(color);
    }
}

void TextTool::onSizeChanged(int size)
{
    m_size = size;
    m_font.setPointSize(m_size + BASE_POINT_SIZE);
    refreshTextArea();
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::refreshTextArea()
{
    if (m_text.isEmpty()) {
        m_textArea.setSize(QSize());
        return;
    }
    const int val = 5;
    const QFontMetrics fm(m_font);
    QSize fontsize(fm.boundingRect(QRect(), 0, m_text).size());
    fontsize.setWidth(fontsize.width() + val * 2);
    fontsize.setHeight(fontsize.height() + val * 2);
    m_textArea.setSize(fontsize);
}

void TextTool::updateText(const QString& newText)
{
    m_text = newText;
    refreshTextArea();
}

void TextTool::updateFamily(const QString& text)
{
    m_font.setFamily(text);
    refreshTextArea();
    if (m_textOld.isEmpty()) {
        ConfigHandler().setFontFamily(m_font.family());
    }
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::updateFontUnderline(const bool underlined)
{
    m_font.setUnderline(underlined);
    refreshTextArea();
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::updateFontStrikeOut(const bool strikeout)
{
    m_font.setStrikeOut(strikeout);
    refreshTextArea();
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::updateFontWeight(const QFont::Weight weight)
{
    m_font.setWeight(weight);
    refreshTextArea();
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::updateFontItalic(const bool italic)
{
    m_font.setItalic(italic);
    refreshTextArea();
    if (m_widget != nullptr) {
        m_widget->setFont(m_font);
    }
}

void TextTool::updateFontShadow(const bool shadow)
{
    m_shadow = shadow;
    if (m_textOld.isEmpty()) {
        ConfigHandler().setDrawTextShadow(m_shadow);
    }
    if (m_widget != nullptr) {
        m_widget->setShadow(m_shadow);
    }
}

void TextTool::move(const QPoint& pos)
{
    m_textArea.moveTo(pos);
}

void TextTool::updateAlignment(Qt::AlignmentFlag alignment)
{
    m_alignment = alignment;
    if (m_widget != nullptr) {
        m_widget->setAlignment(m_alignment);
    }
}

const QPoint* TextTool::pos()
{
    m_currentPos = m_textArea.topLeft();
    return &m_currentPos;
}

void TextTool::setEditMode(bool editMode)
{
    if (editMode) {
        m_textOld = m_text;
    }
    CaptureTool::setEditMode(editMode);
}

bool TextTool::isChanged()
{
    return QString::compare(m_text, m_textOld, Qt::CaseSensitive) != 0;
}
