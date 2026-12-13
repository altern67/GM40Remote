#include "settingsdialog.h"
#include "ui_settingsdialog.h"
#include "gm40storage.h"

#include <QFileDialog>
#include <QDir>

SettingsDialog::SettingsDialog(int currentChannel,
                               bool autoConnect,
                               bool globalSoak,
                               bool globalEq,
                               int channelCompPct,
                               const QString &defaultDir,
                               QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::SettingsDialog)
{
    ui->setupUi(this);

    if (ui->channelCombo->count() == 0) {
        ui->channelCombo->addItem("OMNI (All Channels)");
        for (int ch = 1; ch <= 16; ++ch) {
            ui->channelCombo->addItem(QString("Channel %1").arg(ch));
        }
    }

    int comboIdx = (currentChannel == -1) ? 0 : (currentChannel + 1);
    ui->channelCombo->setCurrentIndex(comboIdx);
    ui->chkAutoConnect->setChecked(autoConnect);
    ui->chkGlobalSoak->setChecked(globalSoak);
    ui->chkGlobalPowerEq->setChecked(globalEq);
    ui->spinChannelComp->setValue(channelCompPct);

    QString hkDefaultDir = appDefaultFallbackDir();
    QString initialDir = defaultDir.isEmpty() ? hkDefaultDir : defaultDir;
    QDir().mkpath(initialDir);
    ui->editDefaultDir->setText(initialDir);

    connect(ui->btnBrowseDir, &QPushButton::clicked, this, [this]() {
        QString chosen = QFileDialog::getExistingDirectory(this,
                                                           "Select Default Library Folder",
                                                           ui->editDefaultDir->text());
        if (!chosen.isEmpty()) {
            ui->editDefaultDir->setText(chosen);
        }
    });

    connect(ui->btnResetDir, &QPushButton::clicked, this, [this, hkDefaultDir]() {
        QDir().mkpath(hkDefaultDir);
        ui->editDefaultDir->setText(hkDefaultDir);
    });
}

SettingsDialog::~SettingsDialog()
{
    delete ui;
}

int SettingsDialog::selectedChannel() const
{
    int idx = ui->channelCombo->currentIndex();
    return (idx == 0) ? -1 : (idx - 1);
}

bool SettingsDialog::isAutoConnect() const
{
    return ui->chkAutoConnect->isChecked();
}

bool SettingsDialog::isGlobalSoak() const
{
    return ui->chkGlobalSoak->isChecked();
}

bool SettingsDialog::isGlobalPowerEq() const
{
    return ui->chkGlobalPowerEq->isChecked();
}

int SettingsDialog::channelCompensationPct() const
{
    return ui->spinChannelComp->value();
}

QString SettingsDialog::defaultDirectory() const
{
    return ui->editDefaultDir->text();
}
