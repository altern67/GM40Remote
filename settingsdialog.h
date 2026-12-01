#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QPushButton>

namespace Ui {
class SettingsDialog;
}

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(int currentChannel,
                            bool globalSoak,
                            bool globalEq,
                            const QString &defaultDir,
                            QWidget *parent = nullptr);
    ~SettingsDialog();

    int selectedChannel() const;
    bool isGlobalSoak() const;
    bool isGlobalPowerEq() const;
    QString defaultDirectory() const;

private:
    Ui::SettingsDialog *ui;
    QLineEdit *m_editDefaultDir = nullptr;
    QPushButton *m_btnBrowseDir = nullptr;
};

#endif // SETTINGSDIALOG_H
