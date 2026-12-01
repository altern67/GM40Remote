#include "settingsdialog.h"
#include "ui_settingsdialog.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QFileDialog>
#include <QDir>

SettingsDialog::SettingsDialog(int currentChannel,
                               bool globalSoak,
                               bool globalEq,
                               const QString &defaultDir,
                               QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::SettingsDialog)
{
    ui->setupUi(this);

    // Remplit la liste des canaux MIDI si elle est vide dans le .ui
    if (ui->channelCombo->count() == 0) {
        ui->channelCombo->addItem("OMNI (All Channels)");
        for (int ch = 1; ch <= 16; ++ch) {
            ui->channelCombo->addItem(QString("Channel %1").arg(ch));
        }
    }

    int comboIdx = (currentChannel == -1) ? 0 : (currentChannel + 1);
    ui->channelCombo->setCurrentIndex(comboIdx);
    ui->chkGlobalSoak->setChecked(globalSoak);
    ui->chkGlobalPowerEq->setChecked(globalEq);

    // Répertoire par défaut : ~/.config/Hughes&Kettner
    QString hkDefaultDir = QDir::homePath() + "/.config/Hughes&Kettner";
    QString initialDir = defaultDir.isEmpty() ? hkDefaultDir : defaultDir;
    QDir().mkpath(initialDir);

    // Ajout dynamique du sélecteur de répertoire par défaut dans la boîte de dialogue
    QHBoxLayout *dirLayout = new QHBoxLayout();
    QLabel *lblDir = new QLabel("Default Folder:", this);
    m_editDefaultDir = new QLineEdit(initialDir, this);
    m_editDefaultDir->setReadOnly(true);
    m_btnBrowseDir = new QPushButton("Browse...", this);
    QPushButton *btnResetDir = new QPushButton("Default", this);
    btnResetDir->setToolTip("Reset to ~/.config/Hughes&Kettner");

    dirLayout->addWidget(lblDir);
    dirLayout->addWidget(m_editDefaultDir, 1);
    dirLayout->addWidget(m_btnBrowseDir);
    dirLayout->addWidget(btnResetDir);

    if (auto *mainLay = qobject_cast<QVBoxLayout*>(this->layout())) {
        int btnIdx = mainLay->indexOf(ui->buttonBox);
        if (btnIdx >= 0) mainLay->insertLayout(btnIdx, dirLayout);
        else mainLay->addLayout(dirLayout);
    }

    connect(m_btnBrowseDir, &QPushButton::clicked, this, [this]() {
        QString chosen = QFileDialog::getExistingDirectory(this,
                                                           "Select Default Library Folder",
                                                           m_editDefaultDir->text());
        if (!chosen.isEmpty()) {
            m_editDefaultDir->setText(chosen);
        }
    });

    connect(btnResetDir, &QPushButton::clicked, this, [this, hkDefaultDir]() {
        QDir().mkpath(hkDefaultDir);
        m_editDefaultDir->setText(hkDefaultDir);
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

bool SettingsDialog::isGlobalSoak() const
{
    return ui->chkGlobalSoak->isChecked();
}

bool SettingsDialog::isGlobalPowerEq() const
{
    return ui->chkGlobalPowerEq->isChecked();
}

QString SettingsDialog::defaultDirectory() const
{
    return m_editDefaultDir ? m_editDefaultDir->text() : (QDir::homePath() + "/.config/Hughes&Kettner");
}
