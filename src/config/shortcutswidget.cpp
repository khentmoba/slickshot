// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2020 Yurii Puchkov at Namecheap & Contributors

#include "shortcutswidget.h"
#include "config/setshortcutwidget.h"
#include "core/qguiappcurrentscreen.h"
#include "tools/capturetool.h"
#include "tools/toolfactory.h"
#include "utils/confighandler.h"
#include "utils/globalvalues.h"
#include "utils/snippingtoolmanager.h"

#include <QCheckBox>
#include <QCursor>
#include <QDir>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMap>
#include <QMessageBox>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QSignalBlocker>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>

ShortcutsWidget::ShortcutsWidget(QWidget* parent)
  : QWidget(parent)
{
    // No WA_DeleteOnClose: this widget is embedded in the ConfigWindow tab
    // and owned by it; a close() must not self-delete it out from under the
    // parent's raw m_shortcuts pointer.
    setWindowIcon(QIcon(GlobalValues::iconPath()));
    setWindowTitle(tr("Hot Keys"));

    if (QScreen* screen = QGuiAppCurrentScreen().currentScreen()) {
        QRect position = frameGeometry();
        position.moveCenter(screen->availableGeometry().center());
        move(position.topLeft());
    }

    m_layout = new QVBoxLayout(this);
    m_layout->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);

#if defined(Q_OS_WIN)
    initReplaceSnippingToolCheckbox();
#endif

    initInfoTable();
    // Audit (perf): fileChanged fires for every settings write, but only
    // shortcut-key edits change this table. The old wiring rebuilt every
    // tool on each write (debounced tool-size flushes during a capture
    // with Settings open triggered repeated rebuilds). Compare the cheap
    // rendered rows -- read via ConfigHandler::shortcut(), no tool
    // construction -- and skip the rebuild when nothing changed.
    m_renderedShortcutRows = renderedShortcutRows();
    connect(ConfigHandler::getInstance(),
            &ConfigHandler::fileChanged,
            this,
            [this]() {
                const QStringList current = renderedShortcutRows();
                if (current != m_renderedShortcutRows) {
                    m_renderedShortcutRows = current;
                    populateInfoTable();
                }
#if defined(Q_OS_WIN)
                // Keep the checkbox an honest mirror of actual registry
                // state after external edits or another tool claiming
                // ms-screenclip (H2). QSignalBlocker avoids re-entry into
                // the clicked handler.
                if (m_replaceSnippingToolCheckbox != nullptr) {
                    const QSignalBlocker blocker(
                      m_replaceSnippingToolCheckbox);
                    m_replaceSnippingToolCheckbox->setChecked(
                      m_config.replaceSnippingTool() &&
                      SnippingToolManager::isSnippingToolReplaced());
                }
#endif
            });
}

void ShortcutsWidget::initInfoTable()
{
    m_table = new QTableWidget(this);
    m_table->setToolTip(tr("Available shortcuts in the screen capture mode."));

    m_layout->addWidget(m_table);

    m_table->setColumnCount(2);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->verticalHeader()->hide();

    // header creation
    QStringList names;
    names << tr("Description") << tr("Key");
    m_table->setHorizontalHeaderLabels(names);
    connect(m_table,
            &QTableWidget::cellClicked,
            this,
            &ShortcutsWidget::onShortcutCellClicked);

    // populate with dynamic data
    populateInfoTable();

    // adjust size
    m_table->horizontalHeader()->setMinimumSectionSize(200);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSizePolicy(QSizePolicy::Expanding,
                                               QSizePolicy::Expanding);
    m_table->resizeColumnsToContents();
    m_table->resizeRowsToContents();
}

QStringList ShortcutsWidget::renderedShortcutRows()
{
    // Cheap discriminating values only: every value loadShortcuts() renders
    // from, read straight from config with no tool construction (tool
    // descriptions are static per build). Review D1: the key must cover
    // copyOnDoubleClick (the "Left Double-click" row), every appended
    // non-button/global action, and the Windows replaceSnippingTool rows
    // -- an incomplete key left the table stale when those changed
    // elsewhere (e.g. GeneralConf) while this widget lived. Non-const
    // because ConfigHandler getters are non-const.
    QStringList rows;
    auto* config = &m_config;
    const auto buttonTypes = CaptureToolButton::getIterableButtonTypes();
    for (const CaptureTool::Type& t : buttonTypes) {
        const QString shortcutName = QVariant::fromValue(t).toString();
        rows << shortcutName << config->shortcut(shortcutName);
    }
    rows << QStringLiteral("copyOnDoubleClick:")
         << (config->copyOnDoubleClick() ? QStringLiteral("1")
                                         : QStringLiteral("0"));
#if defined(Q_OS_WIN)
    // Include the live registry verdict too: another tool claiming
    // ms-screenclip (or a failed registry write) must refresh the table
    // and the checkbox even when this config bool is unchanged (H2).
    rows << QStringLiteral("snippingReplaced:")
         << (SnippingToolManager::isSnippingToolReplaced()
               ? QStringLiteral("1")
               : QStringLiteral("0"));
    // The "Capture screen" Print Screen row depends on the hijack
    // verdict alone, which isSnippingToolReplaced() ANDs together
    // (review D5): a hijack-only change must refresh it too.
    rows << QStringLiteral("printScreenHijackDisabled:")
         << (SnippingToolManager::isPrintScreenHijackDisabled()
               ? QStringLiteral("1")
               : QStringLiteral("0"));
#endif
    static const QStringList extraActions = {
        QStringLiteral("TYPE_TOGGLE_PANEL"),
        QStringLiteral("TYPE_GRAB_COLOR"),
        QStringLiteral("TYPE_RESIZE_LEFT"),
        QStringLiteral("TYPE_RESIZE_RIGHT"),
        QStringLiteral("TYPE_RESIZE_UP"),
        QStringLiteral("TYPE_RESIZE_DOWN"),
        QStringLiteral("TYPE_SYM_RESIZE_LEFT"),
        QStringLiteral("TYPE_SYM_RESIZE_RIGHT"),
        QStringLiteral("TYPE_SYM_RESIZE_UP"),
        QStringLiteral("TYPE_SYM_RESIZE_DOWN"),
        QStringLiteral("TYPE_SELECT_ALL"),
        QStringLiteral("TYPE_MOVE_LEFT"),
        QStringLiteral("TYPE_MOVE_RIGHT"),
        QStringLiteral("TYPE_MOVE_UP"),
        QStringLiteral("TYPE_MOVE_DOWN"),
        QStringLiteral("TYPE_COMMIT_CURRENT_TOOL"),
        QStringLiteral("TYPE_DELETE_CURRENT_TOOL"),
        QStringLiteral("TYPE_CANCEL"),
        QStringLiteral("TYPE_CLOSE_ACTIVE_PIN_WINDOW"),
        QStringLiteral("TAKE_SCREENSHOT"),
        QStringLiteral("TAKE_SCREENSHOT_INSTANT"),
        QStringLiteral("TAKE_SCREENSHOT_NO_OVERLAY"),
        QStringLiteral("SCREENSHOT_HISTORY"),
    };
    for (const QString& name : extraActions) {
        rows << name << config->shortcut(name);
    }
#if defined(Q_OS_WIN)
    rows << QStringLiteral("replaceSnippingTool:")
         << (config->replaceSnippingTool() ? QStringLiteral("1")
                                           : QStringLiteral("0"));
#endif
    return rows;
}

void ShortcutsWidget::populateInfoTable()
{
    // Review D1: keep the rebuild gate in sync with what was just rendered,
    // so the next unrelated fileChanged does not rebuild redundantly once.
    m_renderedShortcutRows = renderedShortcutRows();
    loadShortcuts();
    m_table->setRowCount(m_shortcuts.size());

    // add content
    for (int i = 0; i < m_shortcuts.size(); ++i) {
        const auto& current_shortcut = m_shortcuts.at(i);
        const auto& identifier = current_shortcut.at(0);
        const auto& description = current_shortcut.at(1);
        const auto& key_sequence = current_shortcut.at(2);
        m_table->setItem(i, 0, new QTableWidgetItem(description));

#if defined(Q_OS_MACOS)
        auto* item = new QTableWidgetItem(nativeOSHotKeyText(key_sequence));
#else
        QTableWidgetItem* item = new QTableWidgetItem(key_sequence);
#endif
        item->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(i, 1, item);

        if (identifier.isEmpty()) {
            QFont font;
            font.setBold(true);
            item->setFont(font);
            item->setFlags(item->flags() ^ Qt::ItemIsEnabled);
            m_table->item(i, 1)->setFont(font);
        }
    }

    // Read-only table items
    for (int x = 0; x < m_table->rowCount(); ++x) {
        for (int y = 0; y < m_table->columnCount(); ++y) {
            QTableWidgetItem* item = m_table->item(x, y);
            item->setFlags(item->flags() ^ Qt::ItemIsEditable);
        }
    }
}

void ShortcutsWidget::onShortcutCellClicked(int row, int col)
{
    if (col == 1) {
        // Ignore non-changable shortcuts
        if (Qt::ItemIsEnabled !=
            (Qt::ItemIsEnabled & m_table->item(row, col)->flags())) {
            return;
        }

        QString shortcutName = m_shortcuts.at(row).at(0);
        // QPointer guards the delete below if the dialog ever gains
        // WA_DeleteOnClose (close()-event self-deletion would otherwise
        // make the unconditional delete a double-free).
        QPointer<SetShortcutDialog> setShortcutDialog =
          new SetShortcutDialog(nullptr, shortcutName);
        const int execResult =
          setShortcutDialog ? setShortcutDialog->exec() : QDialog::Rejected;
        // Re-check: a dialog that gained WA_DeleteOnClose self-deletes in
        // accept()/close() before exec() returns, nulling the QPointer.
        if (setShortcutDialog && 0 != execResult) {
            QKeySequence shortcutValue = setShortcutDialog->shortcut();

            // set no shortcut is Backspace
#if defined(Q_OS_MACOS)
            if (shortcutValue == QKeySequence(Qt::CTRL | Qt::Key_Backspace)) {
                shortcutValue = QKeySequence("");
            }
#else
            if (shortcutValue == QKeySequence(Qt::Key_Backspace)) {
                shortcutValue = QKeySequence("");
            }
#endif
            if (m_config.setShortcut(shortcutName, shortcutValue.toString())) {
                populateInfoTable();
            }
        }
        delete setShortcutDialog;
    }
}

void ShortcutsWidget::loadShortcuts()
{
    m_shortcuts.clear();
    auto buttonTypes = CaptureToolButton::getIterableButtonTypes();

    // Descriptions are static per type. Construct each prototype tool at
    // most once per widget and cache its description string, instead of
    // allocating a full tool (with config reads) on every table rebuild
    // (H/M4). The tools still get built once to harvest the strings.
    static const QMap<CaptureTool::Type, QString> kToolDescriptions = [] {
        QMap<CaptureTool::Type, QString> descriptions;
        for (const CaptureTool::Type& t :
             CaptureToolButton::getIterableButtonTypes()) {
            CaptureTool* tool = ToolFactory().CreateTool(t);
            if (tool != nullptr) {
                descriptions.insert(t, tool->description());
                delete tool;
            }
        }
        return descriptions;
    }();

    // get shortcuts names from capture buttons
    for (const CaptureTool::Type& t : buttonTypes) {
        const QString description = kToolDescriptions.value(t);
        if (description.isNull()) {
            continue;
        }
        QString shortcutName = QVariant::fromValue(t).toString();
        appendShortcut(shortcutName, description);
        if (shortcutName == "TYPE_COPY") {
            if (m_config.copyOnDoubleClick()) {
                m_shortcuts << (QStringList() << "" << description
                                              << tr("Left Double-click"));
            }
        }
    }

    // additional tools that don't have their own buttons
    appendShortcut("TYPE_TOGGLE_PANEL", tr("Toggle side panel"));
    appendShortcut("TYPE_GRAB_COLOR", tr("Grab a color from the screen"));
    appendShortcut("TYPE_RESIZE_LEFT", tr("Resize selection left 1px"));
    appendShortcut("TYPE_RESIZE_RIGHT", tr("Resize selection right 1px"));
    appendShortcut("TYPE_RESIZE_UP", tr("Resize selection up 1px"));
    appendShortcut("TYPE_RESIZE_DOWN", tr("Resize selection down 1px"));
    appendShortcut("TYPE_SYM_RESIZE_LEFT",
                   tr("Symmetrically decrease width by 2px"));
    appendShortcut("TYPE_SYM_RESIZE_RIGHT",
                   tr("Symmetrically increase width by 2px"));
    appendShortcut("TYPE_SYM_RESIZE_UP",
                   tr("Symmetrically increase height by 2px"));
    appendShortcut("TYPE_SYM_RESIZE_DOWN",
                   tr("Symmetrically decrease height by 2px"));
    appendShortcut("TYPE_SELECT_ALL", tr("Select entire screen"));
    appendShortcut("TYPE_MOVE_LEFT", tr("Move selection left 1px"));
    appendShortcut("TYPE_MOVE_RIGHT", tr("Move selection right 1px"));
    appendShortcut("TYPE_MOVE_UP", tr("Move selection up 1px"));
    appendShortcut("TYPE_MOVE_DOWN", tr("Move selection down 1px"));
    appendShortcut("TYPE_COMMIT_CURRENT_TOOL", tr("Commit text in text area"));
    appendShortcut("TYPE_DELETE_CURRENT_TOOL",
                   tr("Delete selected drawn object"));
    appendShortcut("TYPE_CANCEL", tr("Cancel current selection"));
    appendShortcut("TYPE_CLOSE_ACTIVE_PIN_WINDOW",
                   tr("Close Active Pinned Window"));
    // non-editable shortcuts have an empty shortcut name

    m_shortcuts << (QStringList() << "" << QObject::tr("Quit capture")
                                  << QKeySequence(Qt::Key_Escape).toString());

    // Global hotkeys
#if defined(Q_OS_MACOS)
    appendShortcut("TAKE_SCREENSHOT", tr("Capture screen"));
    appendShortcut("TAKE_SCREENSHOT_INSTANT",
                   tr("Capture region to clipboard"));
    appendShortcut("TAKE_SCREENSHOT_NO_OVERLAY",
                   tr("Instant capture (no overlay)"));
#ifdef ENABLE_IMGUR
    appendShortcut("SCREENSHOT_HISTORY", tr("Screenshot history"));
#endif
#elif defined(Q_OS_WIN)
    if (ConfigHandler().replaceSnippingTool()) {
        m_shortcuts << (QStringList()
                        << ""
                        << QObject::tr(
                             "Capture screen (Snipping Tool replacement)")
                        << "Win+Shift+S");
        m_shortcuts << (QStringList() << "" << QObject::tr("Capture screen")
                                      << "Print Screen");
#ifdef ENABLE_IMGUR
        m_shortcuts << (QStringList() << "" << QObject::tr("Screenshot history")
                                      << "Shift+Print Screen");
#endif
    } else {
        if (SnippingToolManager::isPrintScreenHijackDisabled()) {
            m_shortcuts << (QStringList() << "" << QObject::tr("Capture screen")
                                          << "Print Screen");
        }
    }
    appendShortcut("TAKE_SCREENSHOT", tr("Capture screen"));
    appendShortcut("TAKE_SCREENSHOT_INSTANT",
                   tr("Capture region to clipboard"));
    appendShortcut("TAKE_SCREENSHOT_NO_OVERLAY",
                   tr("Instant capture (no overlay)"));
#ifdef ENABLE_IMGUR
    if (!ConfigHandler().replaceSnippingTool()) {
        m_shortcuts << (QStringList() << "" << QObject::tr("Screenshot history")
                                      << "Shift+Print Screen");
    }
#endif
#else
    // TODO - Linux doesn't support global shortcuts for (XServer and Wayland),
    // possibly it will be solved in the QHotKey library later. So it is
    // disabled for now.
#endif
    m_shortcuts << (QStringList()
                    << "" << QObject::tr("Show color picker") << "Right Click");
    m_shortcuts << (QStringList() << "" << QObject::tr("Change the tool's size")
                                  << "Mouse Wheel");
}

void ShortcutsWidget::appendShortcut(const QString& shortcutName,
                                     const QString& description)
{
    QString shortcut = ConfigHandler().shortcut(shortcutName);
    m_shortcuts << (QStringList()
                    << shortcutName
                    << QObject::tr(description.toStdString().c_str())
                    << shortcut.replace("Return", "Enter"));
}

#if defined(Q_OS_MACOS)
const QString& ShortcutsWidget::nativeOSHotKeyText(const QString& text)
{
    m_res = text;
    m_res.replace("Ctrl+", "⌘");
    m_res.replace("Alt+", "⌥");
    m_res.replace("Meta+", "⌃");
    m_res.replace("Shift+", "⇧");
    return m_res;
}
#endif

#if defined(Q_OS_WIN)
void ShortcutsWidget::initReplaceSnippingToolCheckbox()
{
    m_replaceSnippingToolCheckbox =
      new QCheckBox(tr("Replace Windows Snipping Tool (Win+Shift+S, Print "
                       "Screen, Screen Snip)"),
                    this);
    m_replaceSnippingToolCheckbox->setToolTip(tr(
      "Intercepts Win+Shift+S, Print Screen, and system screen clipping to use "
      "SlickShot instead of the default Windows Snipping Tool."));

    m_replaceSnippingToolCheckbox->setChecked(
      ConfigHandler().replaceSnippingTool() &&
      SnippingToolManager::isSnippingToolReplaced());

    m_layout->addWidget(m_replaceSnippingToolCheckbox);

    connect(m_replaceSnippingToolCheckbox,
            &QCheckBox::clicked,
            this,
            [this](bool checked) {
                if (checked) {
                    if (SnippingToolManager::replaceSnippingTool()) {
                        ConfigHandler().setReplaceSnippingTool(true);
                    } else {
                        QMessageBox::warning(
                          this,
                          tr("SlickShot"),
                          tr("Unable to update registry settings to replace "
                             "Snipping Tool."));
                        m_replaceSnippingToolCheckbox->setChecked(false);
                    }
                } else {
                    if (SnippingToolManager::restoreSnippingTool()) {
                        ConfigHandler().setReplaceSnippingTool(false);
                    } else {
                        QMessageBox::warning(
                          this,
                          tr("SlickShot"),
                          tr("Unable to update registry settings to restore "
                             "Snipping Tool."));
                        m_replaceSnippingToolCheckbox->setChecked(true);
                    }
                }
                populateInfoTable();
            });
}
#endif
