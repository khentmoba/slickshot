#include "configerrordetails.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"

#include <QApplication>
#include <QDialogButtonBox>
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

    show();

    // Audit: never processEvents() here -- it delivers input before the
    // modal nesting is established, letting clicks re-enter the resolver
    // while this dialog is mid-construction. Center on the parent/screen
    // geometry without pumping the event loop.
    const QPoint center = parentWidget() != nullptr
                            ? parentWidget()->geometry().center()
                            : geometry().center();
    QRect dialogRect(0, 0, 600, 400);
    dialogRect.moveCenter(center);
    setGeometry(dialogRect);
}
