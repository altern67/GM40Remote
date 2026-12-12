#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>

namespace Ui {
class SettingsDialog;
}

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(int currentChannel,
                            bool autoConnect,
                            bool globalSoak,
                            bool globalEq,
                            int channelCompPct,
                            const QString &defaultDir,
                            QWidget *parent = nullptr);
    ~SettingsDialog();

    int selectedChannel() const;
    bool isAutoConnect() const;
    bool isGlobalSoak() const;
    bool isGlobalPowerEq() const;
    int channelCompensationPct() const;
    QString defaultDirectory() const;

private:
    Ui::SettingsDialog *ui;
};

#endif // SETTINGSDIALOG_H
