#pragma once

#include <QDialog>

class QGridLayout;

class ConfigResolver : public QDialog
{
public:
    ConfigResolver(QWidget* parent = nullptr);

    QGridLayout* layout();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void populate();
    void resetLayout();

    // Guards populate() against re-entry while its Details dialog is open.
    bool m_populating = false;
};
