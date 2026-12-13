#include "configerrordetails.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"

#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QScreen>
#include <QTextEdit>
#include <QVBoxLayout>

ConfigErrorDetails::ConfigErrorDetails(QWidget* parent)
  : QDialog(parent)
{
    // Generate error log message
    QString str;
    AbstractLogger stream(str, AbstractLogger::Error);
    ConfigHandler().checkForErrors(&stream);

    // Set up dialog
    setWindowTitle(tr("Configuration errors"));
    setLayout(new QVBoxLayout(this));

    // Add text display
    auto* textDisplay = new QTextEdit(this);
    textDisplay->setPlainText(str);
    textDisplay->setReadOnly(true);
    layout()->addWidget(textDisplay);

    // Add Ok button
    using BBox = QDialogButtonBox;
    BBox* buttons = new BBox(BBox::Ok);
    layout()->addWidget(buttons);
    connect(buttons, &BBox::clicked, this, [this]() { close(); });

    // Never show()/processEvents() here: it flashes the dialog at its
    // default geometry and delivers input before the modal nesting is
    // established, letting clicks re-enter the resolver mid-construction.
    // Size/position before the caller's exec(), centered on the parent
    // screen (or the primary screen) without pumping the event loop.
    QRect dialogRect(0, 0, 600, 400);
    const QWidget* anchor = parentWidget();
    const QScreen* screen = anchor ? anchor->screen() : nullptr;
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen) {
        const QRect available = screen->availableGeometry();
        dialogRect.moveCenter(available.center());
        // Never exceed a small display: shrink to fit available geometry.
        dialogRect = dialogRect.intersected(available);
    }
    setGeometry(dialogRect);
}
