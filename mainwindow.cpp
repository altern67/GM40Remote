#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "settingsdialog.h"
#include "presetselectordialog.h"
#include "shortcutsdialog.h"
#include "libraryeditordialog.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QTextBrowser>
#include <QDialogButtonBox>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_midi(new Gm40MidiController(this))
{
    ui->setupUi(this);
    setWindowTitle(QString("Hughes & Kettner GM40Remote - Linux v%1").arg(qApp->applicationVersion()));
    setMinimumSize(1104, 1104);

    createMenus();
    setupMidiConnections();

    // Initialisation des sélecteurs rotatifs QML
    ui->modSelector->setOptions({"Chorus", "Flanger", "Phaser", "Tremolo"}, "Modulation");
    ui->channelSelector->setOptions({"Clean", "Crunch", "Lead", "Ultra"}, "Channel");

    // Changement de canal avec compensation Gain/Volume réversible en %
    ui->channelSelector->onSelectorChanged = [this](int index) {
        if (m_isApplyingPreset) return;

        int newCh = std::clamp(index, 0, 3);
        int oldCh = std::clamp(m_lastChannelIndex, 0, 3);
        m_lastChannelIndex = newCh;

        PresetData current = captureCurrentUiState();
        bool wasHighGain = (oldCh >= 2);
        bool isHighGain  = (newCh >= 2);

        computeChannelCompensation(m_channelCompPct, wasHighGain, isHighGain,
                                   m_hasChannelCompRef, m_refWasHighGain, m_refGain, m_refVolume,
                                   current.gain, current.volume);

        int channelValues[] = {0, 42, 84, 126};
        current.channelType = channelValues[newCh];

        ui->knobGain->blockSignals(true);
        ui->knobGain->setValue(current.gain);
        ui->valGain->setText(QString::number(current.gain));
        ui->knobGain->blockSignals(false);

        ui->knobVolume->blockSignals(true);
        ui->knobVolume->setValue(current.volume);
        ui->valVolume->setText(QString::number(current.volume));
        ui->knobVolume->blockSignals(false);

        sendPresetToAmp(-1, current);
        syncMutedEffectsToAmp();
        markPresetAsModified();

        const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};
        ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>📤 [TX] Channel -> %1 (Gain: %2, Vol: %3, Comp: %4%)</font>")
                                    .arg(channels.at(newCh))
                                    .arg(current.gain)
                                    .arg(current.volume)
                                    .arg(m_channelCompPct));
    };

    // Interrupteurs On/Off
    connect(ui->btnBoost,        &QToolButton::toggled, this, [this](bool checked) { sendMidiSysExParam(64, checked ? 127 : 0); markPresetAsModified(); });
    connect(ui->btnFxLoop,       &QToolButton::toggled, this, [this](bool checked) { sendMidiSysExParam(55, checked ? 127 : 0); markPresetAsModified(); });
    connect(ui->btnNoiseGate,    &QToolButton::toggled, this, [this](bool checked) { sendMidiSysExParam(63, checked ? 127 : 0); markPresetAsModified(); });
    connect(ui->btnMute, &QToolButton::toggled, this, [this](bool checked) {
        if (checked) m_lastMutesByte |= 0x01;
        else         m_lastMutesByte &= ~0x01;
        sendMidiSysExParam(9, checked ? 127 : 0);
    });

    connect(ui->btnReverbSwitch, &QToolButton::toggled, this, [this](bool checked) {
        if (checked) m_lastMutesByte &= ~0x04;
        else         m_lastMutesByte |= 0x04;
        sendMidiSysExParam(54, checked ? 127 : 0);
        if (checked) {
            sendMidiSysExParam(29, ui->knobRevLevel->value());
        }
        markPresetAsModified();
    });

    if (auto *btnMod = ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
        connect(btnMod, &QToolButton::toggled, this, [this](bool checked) {
            if (checked) m_lastMutesByte &= ~0x08;
            else         m_lastMutesByte |= 0x08;
            sendMidiSysExParam(52, checked ? 127 : 0);
            if (checked) {
                sendMidiSysExParam(1, ui->knobModIntensity->value());
            }
            markPresetAsModified();
        });
    }
    if (auto *btnDel = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
        connect(btnDel, &QToolButton::toggled, this, [this](bool checked) {
            if (checked) m_lastMutesByte &= ~0x02;
            else         m_lastMutesByte |= 0x02;
            sendMidiSysExParam(53, checked ? 127 : 0);
            if (checked) {
                sendMidiSysExParam(28, ui->knobDelLevel->value());
            }
            markPresetAsModified();
        });
    }


    // Power Soak (Paramètre SysEx 30)
    m_powerSoakGroup = new QButtonGroup(this);
    m_powerSoakGroup->setExclusive(true);
    m_powerSoakGroup->addButton(ui->btnSoakNoSp, 0);
    m_powerSoakGroup->addButton(ui->btnSoak1W,   1);
    m_powerSoakGroup->addButton(ui->btnSoak5W,   2);
    m_powerSoakGroup->addButton(ui->btnSoak20W,  3);
    m_powerSoakGroup->addButton(ui->btnSoak40W,  4);
    connect(m_powerSoakGroup, &QButtonGroup::idClicked, this, [this](int id) {
        int soakValues[] = {0, 32, 64, 96, 127};
        sendMidiSysExParam(30, soakValues[std::clamp(id, 0, 4)]);
        QSettings(settingsFilePath(), QSettings::IniFormat).setValue("global/lastSoakId", id);
        if (!m_globalPowerSoak) markPresetAsModified();
    });

    // Initialisation du fichier de configuration GM40Remote.conf
    QString libDir   = defaultLibraryDir();
    QString confPath = settingsFilePath();
    bool isFirstRun  = !QFile::exists(confPath);

    QSettings settings(confPath, QSettings::IniFormat);
    if (isFirstRun) {
        settings.setValue("midi/channel", 0);
        settings.setValue("midi/autoConnect", true);
        settings.setValue("global/powerSoak", false);
        settings.setValue("global/powerEq", false);
        settings.setValue("global/lastSoakId", 1);
        settings.setValue("global/channelCompPct", 50);
        settings.setValue("shortcuts/boost", "Space");
        settings.setValue("shortcuts/mute", "M");
        settings.setValue("shortcuts/nextPreset", "Num++");
        settings.setValue("shortcuts/prevPreset", "Num+-");
        settings.setValue("shortcuts/tap", "T");
        settings.setValue("shortcuts/presetList", "L");
        settings.sync();
    }

    QString diskFactoryPath = libDir + "/factory.gm40";
    if (!QFile::exists(diskFactoryPath) && QFile::copy(":/factory.gm40", diskFactoryPath)) {
        QFile::setPermissions(diskFactoryPath,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                  QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }

    m_midiChannel     = settings.value("midi/channel", 0).toInt();
    m_autoConnectMidi = settings.value("midi/autoConnect", true).toBool();
    m_globalPowerSoak = settings.value("global/powerSoak", false).toBool();
    m_globalPowerEq   = settings.value("global/powerEq", false).toBool();
    m_channelCompPct  = settings.value("global/channelCompPct", 50).toInt();

    m_midi->setMidiChannel(m_midiChannel);
    m_midi->setGlobalModes(m_globalPowerSoak, m_globalPowerEq);

    initDefaultPresets();
    QString lastFile   = settings.value("paths/lastLibraryFile").toString();
    QString backupPath = libDir + "/backup_gm40.gm40";
    if (!lastFile.isEmpty() && QFile::exists(lastFile)) {
        loadGm40File(lastFile);
    } else if (QFile::exists(backupPath)) {
        loadGm40File(backupPath);
    } else {
        loadGm40File(diskFactoryPath);
    }

    if (m_globalPowerSoak) {
        int lastSoak = settings.value("global/lastSoakId", 1).toInt();
        if (auto *btn = m_powerSoakGroup->button(lastSoak)) btn->setChecked(true);
    }

    // Édition directe du nom du preset
    ui->presetDisplay->setReadOnly(false);
    ui->presetDisplay->setMaxLength(64);
    connect(ui->presetDisplay, &QLineEdit::editingFinished, this, [this]() {
        QString newName = ui->presetDisplay->text().trimmed();
        if (!newName.isEmpty()) {
            if (newName != m_workingPresets[m_currentPreset].name) {
                m_workingPresets[m_currentPreset].name = newName;
                markPresetAsModified();
            }
        } else {
            updatePresetDisplay();
        }
        ui->presetDisplay->clearFocus();
        this->setFocus();
    });

    // Navigation Header (+ / Preset / -)
    connect(ui->plusButton,    &QPushButton::clicked, this, [this]() { if (m_currentPreset < 127) switchToPreset(m_currentPreset + 1); });
    connect(ui->btnPresetList, &QPushButton::clicked, this, &MainWindow::openPresetSelectorDialog);
    connect(ui->minusButton,   &QPushButton::clicked, this, [this]() { if (m_currentPreset > 0)   switchToPreset(m_currentPreset - 1); });
    // SECTION CURRENT PRESET
    connect(ui->btnRestoreOrig, &QPushButton::clicked, this, [this]() {
        if (m_currentPreset < 0 || m_currentPreset >= m_originalPresets.size()) return;
        m_workingPresets[m_currentPreset] = m_originalPresets[m_currentPreset];
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");
        applyPresetToUi(m_workingPresets[m_currentPreset], true);
        updatePresetDisplay();
        ui->lblCompStatus->setText("Original ●   Modified ○");
        ui->btnCompare->setEnabled(false);
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>↩️ Preset %1 (%2) restored to original values.</font>")
                                    .arg(m_currentPreset + 1)
                                    .arg(m_workingPresets[m_currentPreset].name));
    });

    connect(ui->btnCompare, &QPushButton::clicked, this, [this]() {
        if (m_currentPreset < 0 || m_currentPreset >= m_originalPresets.size()) return;
        if (!m_isComparingOriginal) {
            m_workingPresets[m_currentPreset] = captureCurrentUiState();
            m_isComparingOriginal = true;
            applyPresetToUi(m_originalPresets[m_currentPreset], true);
            updatePresetDisplay();
            ui->lblCompStatus->setText("Original ●   Modified ○");
            ui->btnCompare->setStyleSheet("background-color: #8c6239; color: #ffff00; font-weight: bold;");
            ui->midiLog->appendHtml("<font color='#ffb52c'>⚖️ [COMPARE] Listening to original preset.</font>");
        } else {
            m_isComparingOriginal = false;
            applyPresetToUi(m_workingPresets[m_currentPreset], true);
            updatePresetDisplay();
            ui->lblCompStatus->setText("Original ○   Modified ●");
            ui->btnCompare->setStyleSheet("");
            ui->midiLog->appendHtml("<font color='#45e28a'>⚖️ [COMPARE] Back to modified settings.</font>");
        }
    });

    connect(ui->btnSave, &QPushButton::clicked, this, [this]() {
        PresetData current = captureCurrentUiState();
        m_workingPresets[m_currentPreset] = current;
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");
        QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                 ? m_currentLibraryPath
                                 : (defaultLibraryDir() + "/backup_gm40.gm40");
        saveGm40File(targetFile);
        ui->btnCompare->setEnabled(false);
        if (m_midi->isConnected()) {
            sendPresetToAmp(m_currentPreset, current);
            ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>💾 [SYNC] Preset %1 (%2) saved to Disk &amp; Amplifier.</font>")
                                        .arg(m_currentPreset + 1)
                                        .arg(current.name));
        }
    });

    connect(ui->btnSaveAs, &QPushButton::clicked, this, [this]() {
        PresetData currentPresetData = captureCurrentUiState();
        PresetSelectorDialog dlg(m_workingPresets, m_currentPreset, this);
        dlg.setWindowTitle(QString("Save '%1' to which slot?").arg(currentPresetData.name));
        if (dlg.exec() == QDialog::Accepted) {
            int destIdx = dlg.selectedPresetIndex();
            if (destIdx >= 0 && destIdx < 128) {
                currentPresetData.number = destIdx + 1;
                m_workingPresets[destIdx] = currentPresetData;
                m_currentPreset = destIdx;
                m_isComparingOriginal = false;
                ui->btnCompare->setStyleSheet("");

                QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                         ? m_currentLibraryPath
                                         : (defaultLibraryDir() + "/backup_gm40.gm40");
                saveGm40File(targetFile);
                ui->btnCompare->setEnabled(false);

                if (m_midi->isConnected()) {
                    sendPresetToAmp(destIdx, currentPresetData);
                    sendMidiProgramChange(destIdx);
                    ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>💾 [SYNC] Preset '%1' saved to slot #%2 (Disk &amp; Amplifier).</font>")
                                                .arg(currentPresetData.name)
                                                .arg(destIdx + 1));
                }
                updatePresetDisplay();
                applyPresetToUi(m_workingPresets[m_currentPreset], false);
            }
        }
    });

    connect(ui->swapButton, &QPushButton::clicked, this, [this]() {
        if (!m_isComparingOriginal) {
            m_workingPresets[m_currentPreset] = captureCurrentUiState();
        }
        int srcIdx = m_currentPreset;
        PresetSelectorDialog dlg(m_workingPresets, srcIdx, this);
        dlg.setWindowTitle(QString("Swap '%1' with which slot?").arg(m_workingPresets[srcIdx].name));
        if (dlg.exec() == QDialog::Accepted) {
            int destIdx = dlg.selectedPresetIndex();
            if (destIdx >= 0 && destIdx < 128 && destIdx != srcIdx) {
                std::swap(m_workingPresets[srcIdx], m_workingPresets[destIdx]);
                m_workingPresets[srcIdx].number  = srcIdx + 1;
                m_workingPresets[destIdx].number = destIdx + 1;
                m_currentPreset = destIdx;
                m_isComparingOriginal = false;
                ui->btnCompare->setStyleSheet("");

                QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                         ? m_currentLibraryPath
                                         : (defaultLibraryDir() + "/backup_gm40.gm40");
                saveGm40File(targetFile);
                ui->btnCompare->setEnabled(false);

                if (m_midi->isConnected()) {
                    sendPresetToAmp(srcIdx, m_workingPresets[srcIdx]);
                    QTimer::singleShot(120, this, [this, destIdx]() {
                        if (m_midi && m_midi->isConnected()) {
                            sendPresetToAmp(destIdx, m_workingPresets[destIdx]);
                            sendMidiProgramChange(destIdx);
                        }
                    });
                }
                updatePresetDisplay();
                applyPresetToUi(m_workingPresets[m_currentPreset], false);
                ui->midiLog->appendHtml(QString("<font color='#45e28a'>⇄ Preset '%1' moved to slot #%2 (swapped with #%3).</font>")
                                            .arg(m_workingPresets[destIdx].name)
                                            .arg(destIdx + 1)
                                            .arg(srcIdx + 1));
            }
        }
    });

    connect(ui->btnExport, &QPushButton::clicked, this, [this]() {
        PresetData p = captureCurrentUiState();
        QString safeName = p.name;
        safeName.replace(QRegularExpression("[^a-zA-Z0-9_-]"), "_");
        if (safeName.isEmpty()) safeName = QString("Preset_%1").arg(m_currentPreset + 1);
        QString file = QFileDialog::getSaveFileName(this, "Export Single Preset",
                                                    defaultLibraryDir() + "/" + safeName + ".gmp",
                                                    "GM40 Single Preset (*.gmp)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".gmp", Qt::CaseInsensitive)) file += ".gmp";
        if (!Gm40Storage::saveSinglePreset(file, p)) {
            QMessageBox::warning(this, "Export Error", "Unable to write preset file to disk.");
            return;
        }
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>📤 Preset '%1' exported to %2</font>")
                                    .arg(p.name, QFileInfo(file).fileName()));
    });

    connect(ui->btnImport, &QPushButton::clicked, this, [this]() {
        QString file = QFileDialog::getOpenFileName(this, "Import Single Preset",
                                                    defaultLibraryDir(),
                                                    "GM40 Single Preset (*.gmp)");
        if (file.isEmpty()) return;
        auto reply = QMessageBox::question(this, "Import Preset",
                                           QString("Overwrite current slot #%1 (%2) with '%3'?")
                                               .arg(m_currentPreset + 1)
                                               .arg(m_workingPresets[m_currentPreset].name, QFileInfo(file).fileName()),
                                           QMessageBox::Yes | QMessageBox::No);
        if (reply != QMessageBox::Yes) return;

        PresetData imported = m_workingPresets[m_currentPreset];
        imported.number = m_currentPreset + 1;
        if (!Gm40Storage::loadSinglePreset(file, imported)) {
            QMessageBox::warning(this, "Import Error", "Unable to read the selected .gmp file.");
            return;
        }
        m_workingPresets[m_currentPreset] = imported;
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");
        applyPresetToUi(imported, true);
        updatePresetDisplay();
        markPresetAsModified();
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>📥 Preset '%1' imported into slot #%2 (click Save to keep permanently).</font>")
                                    .arg(imported.name).arg(m_currentPreset + 1));
    });
    // SECTION LIBRARY
    connect(ui->btnBackup,  &QPushButton::clicked, this, [this]() { startFullBackup(true); });
    connect(ui->btnRestore, &QPushButton::clicked, this, &MainWindow::startFullRestore);
    connect(ui->btnLoad,    &QPushButton::clicked, this, [this]() {
        QString file = QFileDialog::getOpenFileName(this, "Load GM40 file", defaultLibraryDir(), "GM40 File (*.gm40)");
        if (!file.isEmpty()) {
            loadGm40File(file);
            if (m_midi->isConnected()) startFullRestore();
        }
    });

    connect(ui->btnLibEditor, &QPushButton::clicked, this, [this]() {
        if (!m_isComparingOriginal) m_workingPresets[m_currentPreset] = captureCurrentUiState();
        LibraryEditorDialog dlg(m_workingPresets, m_currentLibraryPath, this);

        connect(&dlg, &LibraryEditorDialog::auditionPresetRequested, this, [this](const PresetData &p) {
            applyPresetToUi(p, true);
            ui->midiLog->appendHtml(QString("<font color='#ffb52c'>🔊 [AUDITION] Previewing '%1' on amplifier.</font>").arg(p.name));
        });

        connect(&dlg, &LibraryEditorDialog::librarySaved, this, [this](const QVector<PresetData> &presets, const QString &filePath) {
            m_workingPresets = presets;
            m_originalPresets = presets;
            m_currentLibraryPath = filePath;
            m_isComparingOriginal = false;
            ui->btnCompare->setStyleSheet("");
            ui->lblPath->setText(QString("Current library file used : %1").arg(filePath));
            ui->lblCompStatus->setText("Original ●   Modified ○");
            ui->btnCompare->setEnabled(false);
            if (!filePath.startsWith(":/")) {
                QSettings(settingsFilePath(), QSettings::IniFormat).setValue("paths/lastLibraryFile", filePath);
            }
            updatePresetDisplay();
            applyPresetToUi(m_workingPresets[m_currentPreset], false);
            ui->midiLog->appendHtml(QString("<font color='#45e28a'>📚 Library A saved &amp; active: %1</font>")
                                        .arg(QFileInfo(filePath).fileName()));
            if (m_midi->isConnected()) startFullRestore();
        });

        dlg.exec();
        applyPresetToUi(m_workingPresets[m_currentPreset], false);
        updatePresetDisplay();
    });

    connect(ui->btnFactoryReset, &QPushButton::clicked, this, [this]() {
        QString defaultBackup = defaultLibraryDir() + "/backup_gm40.gm40";
        QString targetDiskFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                     ? m_currentLibraryPath : defaultBackup;

        QString confirmMsg = QString("Are you sure you want to perform a Factory Reset?\n\n"
                                     "This will permanently overwrite all 128 presets in:\n%1\n"
                                     "with the original factory settings.").arg(targetDiskFile);
        if (m_midi->isConnected()) confirmMsg += "\n\nThe amplifier's internal memory will also be updated automatically.";

        if (QMessageBox::warning(this, "Confirm Factory Reset", confirmMsg,
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

        loadGm40File(":/factory.gm40");
        ui->btnCompare->setStyleSheet("");
        saveGm40File(targetDiskFile);
        ui->btnCompare->setEnabled(false);
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>🏭 Factory Reset complete: '%1' reset to factory presets.</font>").arg(targetDiskFile));

        if (m_midi->isConnected()) {
            QMessageBox::information(this, "Hardware Synchronization",
                                     "The 128 factory presets will now be sent to your amplifier's internal memory.");
            ui->btnRestore->setEnabled(false);
            ui->btnBackup->setEnabled(false);
            ui->midiLog->appendHtml("<font color='#ffb52c'>⏳ Sending 128 factory presets to amplifier (ACK-synchronized)...</font>");
            m_midi->startFullRestore(m_originalPresets);
        }
    });

    // SECTION DELAY
    QPushButton *tapBtn = ui->remotePanel->findChild<QPushButton*>("btnTap");
    QSpinBox *bpmSpin = ui->remotePanel->findChild<QSpinBox*>("bpmDisplay");
    if (tapBtn) {
        connect(tapBtn, &QPushButton::clicked, this, [this, bpmSpin]() {
            if (!tapTimer.isValid()) { tapTimer.start(); return; }
            qint64 interval = tapTimer.restart();
            if (interval >= 51 && interval <= 1360) {
                int graphVal = delayMsToGraph(static_cast<int>(interval));
                int realMs = graphToDelayMs(graphVal);
                int bpm = std::clamp(static_cast<int>(std::round(60000.0 / realMs)), 44, 1176);
                sendMidiSysExParam(4, graphVal); markPresetAsModified();
                if (bpmSpin) { bpmSpin->blockSignals(true); bpmSpin->setValue(bpm); bpmSpin->blockSignals(false); }
                ui->knobDelTime->blockSignals(true);
                ui->knobDelTime->setValue(graphVal);
                if (ui->valDelTime) {
                    ui->valDelTime->setTextFormat(Qt::RichText);
                    ui->valDelTime->setText(QString("%1<br>%2 ms").arg(graphVal).arg(realMs));
                }
                ui->knobDelTime->blockSignals(false);
            }
        });
    }
    if (bpmSpin) {
        connect(bpmSpin, &QSpinBox::valueChanged, this, [this](int bpm) {
            if (bpm <= 0) return;
            int targetMs = static_cast<int>(std::round(60000.0 / bpm));
            int graphVal = delayMsToGraph(targetMs);
            int realMs = graphToDelayMs(graphVal);
            sendMidiSysExParam(4, graphVal); markPresetAsModified();
            ui->knobDelTime->blockSignals(true);
            ui->knobDelTime->setValue(graphVal);
            if (ui->valDelTime) {
                ui->valDelTime->setTextFormat(Qt::RichText);
                ui->valDelTime->setText(QString("%1<br>%2 ms").arg(graphVal).arg(realMs));
            }
            ui->knobDelTime->blockSignals(false);
        });
    }

    setupKnobLabels();
    if (!m_workingPresets.isEmpty()) applyPresetToUi(m_workingPresets[0], false);

    connect(ui->refreshButton,    &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(ui->connectButton,    &QPushButton::clicked, this, &MainWindow::connectMidi);
    connect(ui->disconnectButton, &QPushButton::clicked, this, [this]() {
        if (!promptSaveModifiedPreset("disconnecting MIDI")) return;
        disconnectMidi();
    });
    ui->disconnectButton->setEnabled(false);

    if (ui->valDelTime && ui->knobDelTime) {
        ui->valDelTime->setTextFormat(Qt::RichText);
        int initialGraphVal = ui->knobDelTime->value();
        ui->valDelTime->setText(QString("%1<br>%2 ms").arg(initialGraphVal).arg(graphToDelayMs(initialGraphVal)));
    }

    m_currentPreset = 0;
    updatePresetDisplay();
    refreshPorts();
    if (m_autoConnectMidi && !settings.value("midi/inputPortName").toString().isEmpty()
        && ui->inputCombo->count() > 0 && ui->outputCombo->count() > 0) {
        QTimer::singleShot(250, this, &MainWindow::connectMidi);
    }
    setupShortcuts();
    ui->presetDisplay->setFocusPolicy(Qt::ClickFocus);
    this->setFocus();
    ui->btnCompare->setEnabled(false);
}

MainWindow::~MainWindow()
{
    disconnectMidi();
    delete ui;
}





void MainWindow::setupMidiConnections()
{
    connect(m_midi, &Gm40MidiController::logMessage, this, [this](const QString &html) {
        if (ui->midiLog) ui->midiLog->appendHtml(html);
    });

    connect(m_midi, &Gm40MidiController::connectionStateChanged, this, [this](bool connected) {
        setLedActive(ui->ledMidiConnected, connected);
        if (!connected) setLedActive(ui->ledAmpSynced, false);
        if (ui->disconnectButton) ui->disconnectButton->setEnabled(connected);
        if (ui->btnRestore) {
            ui->btnRestore->setText("Restore HD -> Amp");
            ui->btnRestore->setEnabled(true);
        }
        if (ui->btnBackup) ui->btnBackup->setEnabled(true);
    });

    connect(m_midi, &Gm40MidiController::ampSynced, this, [this]() {
        setLedActive(ui->ledAmpSynced, true);

        if (m_promptSyncOnAmpResponse) {
            m_promptSyncOnAmpResponse = false;
            QTimer::singleShot(250, this, [this]() {
                if (!m_midi || !m_midi->isConnected()) return;
                QString backupPath = defaultLibraryDir() + "/backup_gm40.gm40";

                if (!QFile::exists(backupPath)) {
                    ui->midiLog->appendHtml("<font color='#ffb52c'>ℹ️ First connection: importing all 128 presets from amplifier...</font>");
                    startFullBackup(false);
                } else {
                    QMessageBox syncBox(this);
                    syncBox.setWindowTitle("Synchronize Amplifier & Library");
                    syncBox.setIcon(QMessageBox::Question);
                    syncBox.setText("Amplifier connected. Do you want to synchronize your 128 presets?");
                    QPushButton *btnAmpToPc = syncBox.addButton("Yes, from AMP", QMessageBox::ActionRole);
                    QPushButton *btnPcToAmp = syncBox.addButton("Yes, from PC", QMessageBox::ActionRole);
                    syncBox.addButton("Skip", QMessageBox::RejectRole);
                    syncBox.exec();

                    if (syncBox.clickedButton() == btnAmpToPc) {
                        startFullBackup(false);
                    } else if (syncBox.clickedButton() == btnPcToAmp) {
                        startFullRestore();
                    }
                }
            });
        }
    });


    connect(m_midi, &Gm40MidiController::programChangeReceived, this, [this](int pgm) {
        if (pgm != m_currentPreset && pgm >= 0 && pgm < m_workingPresets.size()) {
            if (!m_isComparingOriginal) {
                currentWorkingPreset() = captureCurrentUiState();
            }
            m_isComparingOriginal = false;
            m_currentPreset = pgm;

            ui->remotePanel->blockSignals(true);
            updatePresetDisplay();
            applyPresetToUi(currentWorkingPreset(), false);
            ui->lblCompStatus->setText("Original ●   Modified ○");
            ui->btnCompare->setEnabled(false);
            ui->remotePanel->blockSignals(false);
        }

        QString presetName = (pgm >= 0 && pgm < m_workingPresets.size())
                                 ? m_workingPresets[pgm].name
                                 : QString("Preset %1").arg(pgm + 1);
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>📥 [RX Ch.%1] Program Change -> %2 (%3)</font>")
                                    .arg(m_midiChannel + 1).arg(pgm + 1).arg(presetName));
    });

    connect(m_midi, &Gm40MidiController::fullBackupCompleted, this, [this](const QVector<PresetData> &presets, bool askFilePath) {
        QVector<PresetData> factoryFallback;
        Gm40Storage::loadLibrary(":/factory.gm40", factoryFallback);

        QVector<PresetData> merged = presets;
        for (int i = 0; i < merged.size(); ++i) {
            QString existingName = (i < m_workingPresets.size()) ? m_workingPresets[i].name.trimmed() : QString();
            bool hasCustomName = !existingName.isEmpty() &&
                                 existingName.compare("Empty preset", Qt::CaseInsensitive) != 0 &&
                                 existingName != QString("Preset %1").arg(i + 1);

            if (hasCustomName) {
                merged[i].name = existingName;
            } else if (i < factoryFallback.size() && !factoryFallback[i].name.isEmpty()) {
                merged[i].name = factoryFallback[i].name;
            }

            if (i < m_workingPresets.size()) {
                merged[i].extraFields = m_workingPresets[i].extraFields;
            }
        }

        m_workingPresets = merged;
        m_originalPresets = merged;
        ui->btnBackup->setEnabled(true);
        applyPresetToUi(currentWorkingPreset(), false);
        updatePresetDisplay();
        ui->lblCompStatus->setText("Original ●   Modified ○");
        ui->btnCompare->setEnabled(false);

        if (askFilePath) {
            QString file = QFileDialog::getSaveFileName(this, "Save Amplifier Backup",
                                                        defaultLibraryDir() + "/backup_gm40.gm40",
                                                        "GM40 Files (*.gm40)");
            if (!file.isEmpty()) {
                if (!file.endsWith(".gm40", Qt::CaseInsensitive)) file += ".gm40";
                saveGm40File(file);
            }
        } else {
            saveGm40File(defaultLibraryDir() + "/backup_gm40.gm40");
        }
    });

    connect(m_midi, &Gm40MidiController::fullBackupFailed, this, [this](const QString &reason, bool askFilePath) {
        ui->btnBackup->setEnabled(true);
        if (askFilePath) {
            QMessageBox::warning(this, "Backup Failed", reason);
        }
    });

    connect(m_midi, &Gm40MidiController::restoreProgress, this, [this](int current, int total) {
        if (ui->btnRestore) {
            ui->btnRestore->setText(QString("Restoring %1/%2...").arg(current).arg(total));
        }
    });

    connect(m_midi, &Gm40MidiController::fullRestoreCompleted, this, [this]() {
        m_workingPresets = m_originalPresets;
        m_isComparingOriginal = false;
        applyPresetToUi(currentWorkingPreset(), false);
        updatePresetDisplay();
        ui->lblCompStatus->setText("Original ●   Modified ○");
        ui->btnCompare->setEnabled(false);
        if (ui->btnRestore) {
            ui->btnRestore->setText("Restore HD -> Amp");
            ui->btnRestore->setEnabled(true);
        }
        if (ui->btnBackup) ui->btnBackup->setEnabled(true);
        sendMidiProgramChange(m_currentPreset);
    });

    connect(m_midi, &Gm40MidiController::fullRestoreFailed, this, [this](const QString &reason) {
        if (ui->btnRestore) {
            ui->btnRestore->setText("Restore HD -> Amp");
            ui->btnRestore->setEnabled(true);
        }
        if (ui->btnBackup) ui->btnBackup->setEnabled(true);
        QMessageBox::warning(this, "Restore Failed", reason);
    });

    connect(m_midi, &Gm40MidiController::parameterReceived, this, [this](int paramID, int graphVal) {
        QScopedValueRollback<bool> feedbackGuard(m_ignoreMidiFeedback, true);
        QScopedValueRollback<bool> applyGuard(m_isApplyingPreset, true);

        bool isButtonOn = (graphVal != 0);

        ui->btnBoost->blockSignals(true);
        ui->btnReverbSwitch->blockSignals(true);
        ui->btnFxLoop->blockSignals(true);
        ui->btnNoiseGate->blockSignals(true);
        ui->btnMute->blockSignals(true);
        ui->channelSelector->blockSignals(true);
        ui->modSelector->blockSignals(true);
        QToolButton *btnMod = ui->remotePanel->findChild<QToolButton*>("btnModSwitch");
        QToolButton *btnDel = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch");
        if (btnMod) btnMod->blockSignals(true);
        if (btnDel) btnDel->blockSignals(true);

        switch (paramID) {
        case 56:
            if (graphVal != ui->knobGain->value()) m_hasChannelCompRef = false;
            ui->knobGain->setValue(graphVal);
            ui->valGain->setText(QString::number(graphVal));
            break;
        case 57:
            if (graphVal != ui->knobVolume->value()) m_hasChannelCompRef = false;
            ui->knobVolume->setValue(graphVal);
            ui->valVolume->setText(QString::number(graphVal));
            break;
        case 21: ui->knobBass->setValue(graphVal);         ui->valBass->setText(QString::number(graphVal)); break;
        case 22: ui->knobMid->setValue(graphVal);          ui->valMid->setText(QString::number(graphVal)); break;
        case 23: ui->knobTreble->setValue(graphVal);       ui->valTreble->setText(QString::number(graphVal)); break;
        case 25: ui->knobPresence->setValue(graphVal);     ui->valPresence->setText(QString::number(graphVal)); break;
        case 24: ui->knobResonance->setValue(graphVal);    ui->valResonance->setText(QString::number(graphVal)); break;
        case 29: ui->knobRevLevel->setValue(graphVal);     ui->valRevLevel->setText(QString::number(graphVal)); break;
        case 28: ui->knobDelLevel->setValue(graphVal);     ui->valDelLevel->setText(QString::number(graphVal)); break;
        case 27: ui->knobDelFeedback->setValue(graphVal);  ui->valDelFeedback->setText(QString::number(graphVal)); break;
        case 1:  ui->knobModIntensity->setValue(graphVal); ui->valModIntensity->setText(QString::number(graphVal)); break;
        case 12: {
            PresetData tmp;
            tmp.modType = graphVal;
            ui->modSelector->setValue(tmp.modulationTypeIndex());
            ui->knobModRate->setValue(tmp.modulationRate() * 4);
            ui->valModRate->setText(QString::number(tmp.modulationRate()));
            break;
        }
        case 30: {
            PresetData tmp;
            tmp.powerSoak = graphVal;
            if (QAbstractButton *targetBtn = m_powerSoakGroup->button(tmp.powerSoakIndex())) {
                m_powerSoakGroup->blockSignals(true);
                targetBtn->setChecked(true);
                m_powerSoakGroup->blockSignals(false);
            }
            break;
        }
        case 31: {
            PresetData tmp;
            tmp.channelType = graphVal;
            int ch = tmp.channelIndex();
            ui->channelSelector->setValue(ch);
            m_lastChannelIndex = ch;
            break;
        }
        case 4: {
            int delayMs = graphToDelayMs(graphVal);
            ui->knobDelTime->setValue(graphVal);
            if (ui->valDelTime) {
                ui->valDelTime->setTextFormat(Qt::RichText);
                ui->valDelTime->setText(QString("%1<br>%2 ms").arg(graphVal).arg(delayMs));
            }
            QSpinBox *bpmSpin = ui->remotePanel->findChild<QSpinBox*>("bpmDisplay");
            if (bpmSpin && delayMs > 0) {
                bpmSpin->blockSignals(true);
                bpmSpin->setValue(std::clamp(static_cast<int>(std::round(60000.0 / delayMs)), 44, 1176));
                bpmSpin->blockSignals(false);
            }
            break;
        }
        case 63: ui->btnNoiseGate->setChecked(isButtonOn); break;
        case 64: ui->btnBoost->setChecked(isButtonOn); break;
        case 54: ui->btnReverbSwitch->setChecked(isButtonOn); break;
        case 55: ui->btnFxLoop->setChecked(isButtonOn); break;
        case 9:  ui->btnMute->setChecked(isButtonOn); break;
        case 52: if (btnMod) btnMod->setChecked(isButtonOn); break;
        case 53: if (btnDel) btnDel->setChecked(isButtonOn); break;
        default: break;
        }

        ui->btnBoost->blockSignals(false);
        ui->btnReverbSwitch->blockSignals(false);
        ui->btnFxLoop->blockSignals(false);
        ui->btnNoiseGate->blockSignals(false);
        ui->btnMute->blockSignals(false);
        ui->channelSelector->blockSignals(false);
        ui->modSelector->blockSignals(false);
        if (btnMod) btnMod->blockSignals(false);
        if (btnDel) btnDel->blockSignals(false);
    });

    connect(m_midi, &Gm40MidiController::systemConfigReceived, this, [this](bool globalSoak, bool globalEq, int mutesByte) {
        m_globalPowerSoak = globalSoak;
        m_globalPowerEq   = globalEq;
        m_lastMutesByte   = mutesByte;

        ui->btnMute->blockSignals(true);
        ui->btnReverbSwitch->blockSignals(true);
        QToolButton *btnMod = ui->remotePanel->findChild<QToolButton*>("btnModSwitch");
        QToolButton *btnDel = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch");
        if (btnMod) btnMod->blockSignals(true);
        if (btnDel) btnDel->blockSignals(true);

        ui->btnMute->setChecked((mutesByte & 0x01) != 0);
        ui->btnReverbSwitch->setChecked((mutesByte & 0x04) == 0);
        if (btnMod) btnMod->setChecked((mutesByte & 0x08) == 0);
        if (btnDel) btnDel->setChecked((mutesByte & 0x02) == 0);
        ui->btnMute->blockSignals(false);
        ui->btnReverbSwitch->blockSignals(false);
        if (btnMod) btnMod->blockSignals(false);
        if (btnDel) btnDel->blockSignals(false);
    });
    connect(m_midi, &Gm40MidiController::singlePresetDumpReceived, this, [this](const QByteArray &raw47, bool isEditBuffer, int slotNumber) {
        if (raw47.size() < 47) return;
        const unsigned char *data = (const unsigned char *)(raw47.constData());
        auto read14Bit = [&](int msbIdx) -> int {
            return std::clamp((data[msbIdx] * 128) + data[msbIdx + 1], 0, 255);
        };
        bool isFirstSync = !m_initialSyncDone;
        if (!isEditBuffer || isFirstSync) {
            m_currentPreset = std::clamp(slotNumber, 0, 127);
            m_initialSyncDone = true;
            ui->remotePanel->blockSignals(true);
            updatePresetDisplay();
            ui->lblCompStatus->setText("Original ●   Modified ○");
            ui->btnCompare->setEnabled(false);
            ui->remotePanel->blockSignals(false);
        }
        PresetData p = currentWorkingPreset();
        ui->midiLog->appendHtml(QString("📥 [RX] Full parameters for Preset %1 (%2) loaded.")
                                    .arg(m_currentPreset + 1).arg(p.name));
        p.gain          = read14Bit(13);
        p.bass          = read14Bit(15);
        p.mid           = read14Bit(17);
        p.volume        = read14Bit(19);
        p.treble        = read14Bit(21);
        p.resonance     = read14Bit(23);
        p.presence      = read14Bit(25);
        p.reverb        = read14Bit(27);
        p.delayLevel    = read14Bit(29);
        p.delayTime     = read14Bit(31);
        p.delayFeedback = read14Bit(33);
        p.modIntensity  = read14Bit(35);
        p.modType       = read14Bit(37);
        int qqByte = data[43];
        int rrByte = data[44];
        p.noiseGate    = ((qqByte % 2) != 0) ? 127 : 0;
        p.channelType  = std::clamp(rrByte % 4, 0, 3) * 42;
        p.channelBoost = (((rrByte / 4) % 2) != 0) ? 127 : 0;
        p.fxLoop       = (((rrByte / 8) % 2) != 0) ? 127 : 0;
        int soakValues[] = {0, 32, 64, 96, 124};
        p.powerSoak    = soakValues[std::clamp((rrByte / 16) % 8, 0, 4)];
        if (isFirstSync) {
            QScopedValueRollback eqGuard(m_globalPowerEq, false);
            QScopedValueRollback soakGuard(m_globalPowerSoak, false);
            applyPresetToUi(p, false);
            currentWorkingPreset() = captureCurrentUiState();
        } else {
            applyPresetToUi(p, false);
        }
    });
}

void MainWindow::setupKnobLabels()
{
    if (ui->valDelTime) ui->valDelTime->setTextFormat(Qt::RichText);

    ui->knobRevLevel->onValueChanged = [this](int v) {
        ui->valRevLevel->setText(QString::number(v));
        if (!m_ignoreMidiFeedback) {
            bool shouldBeOn = (v > 0);
            if (ui->btnReverbSwitch->isChecked() != shouldBeOn) {
                ui->btnReverbSwitch->setChecked(shouldBeOn);
            }
        }
        sendMidiSysExParam(29, v);
        markPresetAsModified();
    };

    ui->knobDelLevel->onValueChanged = [this](int v) {
        ui->valDelLevel->setText(QString::number(v));
        if (!m_ignoreMidiFeedback) {
            if (auto *btnDel = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
                bool shouldBeOn = (v > 0);
                if (btnDel->isChecked() != shouldBeOn) {
                    btnDel->setChecked(shouldBeOn);
                }
            }
        }
        sendMidiSysExParam(28, v);
        markPresetAsModified();
    };

    ui->knobDelFeedback->onValueChanged = [this](int v){ ui->valDelFeedback->setText(QString::number(v)); sendMidiSysExParam(27, v); markPresetAsModified(); };

    ui->knobModRate->onValueChanged = [this](int v){
        int rate = std::clamp(v / 4, 0, 63);
        ui->valModRate->setText(QString::number(rate));
        int type = std::clamp(ui->modSelector->value(), 0, 3);
        int combined = (type * 64) + rate;
        if (type == 3 && rate == 63) combined = 255;
        sendMidiSysExParam(12, combined);
        markPresetAsModified();
    };

    ui->knobModIntensity->onValueChanged = [this](int v) {
        ui->valModIntensity->setText(QString::number(v));
        if (!m_ignoreMidiFeedback) {
            if (auto *btnMod = ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
                bool shouldBeOn = (v > 0);
                if (btnMod->isChecked() != shouldBeOn) {
                    btnMod->setChecked(shouldBeOn);
                }
            }
        }
        sendMidiSysExParam(1, v);
        markPresetAsModified();
    };

    ui->knobDelTime->onValueChanged = [this](int v){
        int delayMs = graphToDelayMs(v);
        ui->valDelTime->setText(QString("%1<br>%2 ms").arg(v).arg(delayMs));
        sendMidiSysExParam(4, v);
        markPresetAsModified();

        QSpinBox *bpmSpin = ui->remotePanel->findChild<QSpinBox*>("bpmDisplay");
        if (bpmSpin && delayMs > 0) {
            bpmSpin->blockSignals(true);
            bpmSpin->setValue(std::clamp(static_cast<int>(std::round(60000.0 / delayMs)), 44, 1176));
            bpmSpin->blockSignals(false);
        }
    };

    auto sendModulationSysEx = [this]() {
        int type = std::clamp(ui->modSelector->value(), 0, 3);
        int rate = std::clamp(ui->knobModRate->value() / 4, 0, 63);
        int combined = (type * 64) + rate;
        if (type == 3 && rate == 63) combined = 255;
        sendMidiSysExParam(12, combined);
        markPresetAsModified();
    };
    ui->modSelector->onSelectorChanged = [sendModulationSysEx](int) { sendModulationSysEx(); };

    ui->knobGain->onValueChanged   = [this](int v){ if (!m_ignoreMidiFeedback) m_hasChannelCompRef = false; ui->valGain->setText(QString::number(v));   sendMidiSysExParam(56, v); markPresetAsModified(); };
    ui->knobVolume->onValueChanged = [this](int v){ if (!m_ignoreMidiFeedback) m_hasChannelCompRef = false; ui->valVolume->setText(QString::number(v)); sendMidiSysExParam(57, v); markPresetAsModified(); };
    ui->knobBass->onValueChanged      = [this](int v){ ui->valBass->setText(QString::number(v));      sendMidiSysExParam(21, v); markPresetAsModified(); };
    ui->knobMid->onValueChanged       = [this](int v){ ui->valMid->setText(QString::number(v));       sendMidiSysExParam(22, v); markPresetAsModified(); };
    ui->knobTreble->onValueChanged    = [this](int v){ ui->valTreble->setText(QString::number(v));    sendMidiSysExParam(23, v); markPresetAsModified(); };
    ui->knobResonance->onValueChanged = [this](int v){ ui->valResonance->setText(QString::number(v)); sendMidiSysExParam(24, v); if (!m_globalPowerEq) markPresetAsModified(); };
    ui->knobPresence->onValueChanged  = [this](int v){ ui->valPresence->setText(QString::number(v));  sendMidiSysExParam(25, v); if (!m_globalPowerEq) markPresetAsModified(); };
}


void MainWindow::createMenus()
{
    if (ui->actionQuit) connect(ui->actionQuit, &QAction::triggered, this, &QWidget::close);
    if (ui->actionMIDI_Channel) connect(ui->actionMIDI_Channel, &QAction::triggered, this, &MainWindow::openSettingsDialog);
    if (ui->actionShortcuts) connect(ui->actionShortcuts, &QAction::triggered, this, &MainWindow::openShortcutsDialog);

    if (ui->actionAbout) {
        connect(ui->actionAbout, &QAction::triggered, this, [this]() {
            QMessageBox::about(this, "About GM40Remote",
                               QString("<h3>Hughes &amp; Kettner GM40Remote - Linux v%1</h3>"
                                       "<p>ALSA MIDI &amp; SysEx control interface for GrandMeister Deluxe 40.</p>"
                                       "<p><i>Inspired by the Windows version (GrandMeister Desktop Remote) created by <b>Frédéric Borry</b>.</i></p>"
                                       "<p><b>Author:</b> altern67<br>"
                                       "<b>Contact:</b> <a href='mailto:altern67@yahoo.com'>altern67@yahoo.com</a><br>"
                                       "<b>GitHub:</b> <a href='https://github.com'>https://github.com</a><br>"
                                       "<b>License:</b> GNU GPL v3</p>"
                                       "<p><b>Manufacturer:</b> <a href='https://hughes-and-kettner.com'>Hughes &amp; Kettner Official Website</a></p>")
                                   .arg(qApp->applicationVersion()));
        });
    }

    if (ui->actionHelp) {
        connect(ui->actionHelp, &QAction::triggered, this, [this]() {
            QDialog dlg(this);
            dlg.setWindowTitle("User Guide — GM40Remote");
            dlg.resize(760, 620);

            auto *layout = new QVBoxLayout(&dlg);
            auto *browser = new QTextBrowser(&dlg);
            browser->setOpenExternalLinks(true);

            QFile f(":/help.html");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                browser->setHtml(QString::fromUtf8(f.readAll()));
            }
            layout->addWidget(browser);

            auto *btnBox = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
            connect(btnBox, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            layout->addWidget(btnBox);
            dlg.exec();
        });
    }
}

void MainWindow::openSettingsDialog()
{
    QString oldDir = defaultLibraryDir();
    SettingsDialog dlg(m_midiChannel, m_autoConnectMidi, m_globalPowerSoak, m_globalPowerEq, m_channelCompPct, oldDir, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_midiChannel     = dlg.selectedChannel();
        m_autoConnectMidi = dlg.isAutoConnect();
        m_globalPowerSoak = dlg.isGlobalSoak();
        m_globalPowerEq   = dlg.isGlobalPowerEq();
        m_channelCompPct  = dlg.channelCompensationPct();
        QString newDir    = dlg.defaultDirectory();

        m_midi->setMidiChannel(m_midiChannel);
        m_midi->setGlobalModes(m_globalPowerSoak, m_globalPowerEq);

        if (!newDir.isEmpty() && newDir != oldDir) {
            QDir().mkpath(newDir);
            QDir srcDir(oldDir);
            const QStringList files = srcDir.entryList({"*.conf", "*.gm40", "*.gmp"}, QDir::Files);
            for (const QString &fileName : files) {
                QString srcPath = oldDir + "/" + fileName;
                QString dstPath = newDir + "/" + fileName;
                if (QFile::exists(dstPath)) QFile::remove(dstPath);
                QFile::rename(srcPath, dstPath);
            }
            if (m_currentLibraryPath.startsWith(oldDir + "/")) {
                m_currentLibraryPath = newDir + "/" + QFileInfo(m_currentLibraryPath).fileName();
                ui->lblPath->setText(QString("Current library file used : %1").arg(m_currentLibraryPath));
            }
            QString newFactoryPath = newDir + "/factory.gm40";
            if (!QFile::exists(newFactoryPath) && QFile::copy(":/factory.gm40", newFactoryPath)) {
                QFile::setPermissions(newFactoryPath,
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ReadGroup | QFileDevice::ReadOther);
            }
            QString fallbackDir = appDefaultFallbackDir();
            QDir().mkpath(fallbackDir);
            QSettings ptr(fallbackDir + "/.location", QSettings::IniFormat);
            ptr.setValue("defaultDir", newDir);
            ptr.sync();
            if (oldDir != fallbackDir) QDir().rmdir(oldDir);
        }

        QSettings settings(settingsFilePath(), QSettings::IniFormat);
        settings.setValue("midi/channel", m_midiChannel);
        settings.setValue("midi/autoConnect", m_autoConnectMidi);
        settings.setValue("global/powerSoak", m_globalPowerSoak);
        settings.setValue("global/powerEq", m_globalPowerEq);
        settings.setValue("global/channelCompPct", m_channelCompPct);
        if (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/")) {
            settings.setValue("paths/lastLibraryFile", m_currentLibraryPath);
        }
        settings.sync();

        sendSystemConfig();

        QString chText = (m_midiChannel == -1) ? "OMNI" : QString::number(m_midiChannel + 1);
        ui->midiLog->appendHtml(QString("<font color='#45e28a'>⚙️ Settings saved (MIDI: %1 | Global Soak: %2 | Global EQ: %3 | Comp: %4%)</font>")
                                    .arg(chText)
                                    .arg(m_globalPowerSoak ? "ON" : "OFF")
                                    .arg(m_globalPowerEq ? "ON" : "OFF")
                                    .arg(m_channelCompPct));
    }
}
void MainWindow::refreshPorts()
{
    ui->inputCombo->clear();
    ui->outputCombo->clear();

    const auto ports = Gm40MidiController::scanPorts();
    for (const auto &inPort : ports.inputs) {
        ui->inputCombo->addItem(inPort.displayName, inPort.portId);
    }
    for (const auto &outPort : ports.outputs) {
        ui->outputCombo->addItem(outPort.displayName, outPort.portId);
    }

    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    QString savedIn  = settings.value("midi/inputPortName").toString();
    QString savedOut = settings.value("midi/outputPortName").toString();

    auto restoreCombo = [](QComboBox *combo, const QString &savedText) {
        if (savedText.isEmpty()) return;
        int idx = combo->findText(savedText);
        if (idx < 0 && savedText.contains("—")) {
            QString deviceName = savedText.section("—", 1).trimmed();
            for (int i = 0; i < combo->count(); ++i) {
                if (combo->itemText(i).contains(deviceName)) { idx = i; break; }
            }
        }
        if (idx >= 0) combo->setCurrentIndex(idx);
    };

    restoreCombo(ui->inputCombo, savedIn);
    restoreCombo(ui->outputCombo, savedOut);
    ui->midiLog->appendHtml("<font color='#45e28a'>🔄 Physical MIDI ports refreshed.</font>");
}

void MainWindow::connectMidi()
{
    if (m_midi->isConnected()) return;

    QString inData  = ui->inputCombo->currentData().toString();
    QString outData = ui->outputCombo->currentData().toString();
    if (inData.isEmpty() || outData.isEmpty()) {
        QMessageBox::warning(this, "MIDI", "Please select a valid physical interface port.");
        return;
    }

    if (!m_midi->connectPorts(inData, outData)) return;

    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    settings.setValue("midi/inputPortName", ui->inputCombo->currentText());
    settings.setValue("midi/outputPortName", ui->outputCombo->currentText());

    m_initialSyncDone = false;
    m_promptSyncOnAmpResponse = true;

    QTimer::singleShot(100, this, [this]() {
        if (m_midi && m_midi->isConnected()) {
            m_midi->requestAmpState();
        }
    });
}


void MainWindow::disconnectMidi()
{
    if (m_midi) m_midi->disconnectPorts();
}

void MainWindow::initDefaultPresets()
{
    m_originalPresets.resize(128);
    for (int i = 0; i < 128; ++i) {
        m_originalPresets[i].number = i + 1;
        m_originalPresets[i].name = QString("Preset %1").arg(i + 1);
    }
    m_workingPresets = m_originalPresets;
    ui->lblPath->setText("Current library file used : no file loaded");
}

void MainWindow::loadGm40File(const QString &filePath)
{
    if (!Gm40Storage::loadLibrary(filePath, m_originalPresets)) {
        QMessageBox::warning(this, "Invalid Library File",
                             QString("Unable to load library file:\n%1\n\n"
                                     "The file is either unreadable, corrupted, or does not contain all 128 valid presets.")
                                 .arg(filePath));
        return;
    }

    m_workingPresets = m_originalPresets;
    m_currentLibraryPath = filePath;
    m_isComparingOriginal = false;

    ui->lblPath->setText(QString("Current library file used : %1").arg(filePath));
    ui->lblCompStatus->setText("Original ●   Modified ○");
    ui->btnCompare->setEnabled(false);
    applyPresetToUi(currentWorkingPreset(), false);
    updatePresetDisplay();
    ui->midiLog->appendHtml(QString("<font color='#45e28a'>📂 Library loaded: %1</font>").arg(filePath));

    if (!filePath.startsWith(":/")) {
        QSettings(settingsFilePath(), QSettings::IniFormat).setValue("paths/lastLibraryFile", filePath);
    }
}

void MainWindow::saveGm40File(const QString &filePath)
{
    if (!Gm40Storage::saveLibrary(filePath, m_workingPresets)) return;

    m_currentLibraryPath = filePath;
    ui->lblPath->setText(QString("Current library file used : %1").arg(filePath));
    ui->midiLog->appendHtml(QString("<font color='#45e28a'>💾 File saved: %1</font>").arg(filePath));

    m_originalPresets = m_workingPresets;
    ui->lblCompStatus->setText("Original ●   Modified ○");
    ui->btnCompare->setEnabled(false);

    if (!filePath.startsWith(":/")) {
        QSettings(settingsFilePath(), QSettings::IniFormat).setValue("paths/lastLibraryFile", filePath);
    }
}

PresetData MainWindow::captureCurrentUiState() const
{
    PresetData p;
    const PresetData &existing = m_workingPresets[m_currentPreset];

    p.number       = m_currentPreset + 1;
    p.name         = ui->presetDisplay->text().trimmed();
    p.extraFields  = existing.extraFields;
    p.modIntensity = ui->knobModIntensity->value();

    if (m_globalPowerSoak) {
        p.powerSoak = existing.powerSoak;
    } else {
        int soakValues[] = {0, 32, 64, 96, 124};
        int soakId = std::clamp(m_powerSoakGroup->checkedId(), 0, 4);
        p.powerSoak = soakValues[soakId];
    }

    p.delayTime    = ui->knobDelTime->value();
    p.channelType  = std::clamp(ui->channelSelector->value(), 0, 3) * 42;
    p.noiseGate    = ui->btnNoiseGate->isChecked() ? 127 : 0;
    p.channelBoost = ui->btnBoost->isChecked() ? 127 : 0;
    p.bass         = ui->knobBass->value();
    p.mid          = ui->knobMid->value();
    p.treble       = ui->knobTreble->value();

    int mType      = std::clamp(ui->modSelector->value(), 0, 3);
    int mRate      = std::clamp(ui->knobModRate->value() / 4, 0, 63);
    p.modType      = (mType == 3 && mRate == 63) ? 255 : (mType * 64 + mRate);

    if (m_globalPowerEq) {
        p.resonance = existing.resonance;
        p.presence  = existing.presence;
    } else {
        p.resonance = ui->knobResonance->value();
        p.presence  = ui->knobPresence->value();
    }

    p.delayFeedback = ui->knobDelFeedback->value();
    p.volume        = ui->knobVolume->value();
    p.delayLevel    = ui->knobDelLevel->value();
    p.gain          = ui->knobGain->value();
    p.reverb        = ui->knobRevLevel->value();
    p.fxLoop        = ui->btnFxLoop->isChecked() ? 127 : 0;
    return p;
}


void MainWindow::applyPresetToUi(const PresetData &p, bool sendToAmp)
{
    m_hasChannelCompRef = false;
    m_isApplyingPreset = true;

    auto setAllSignalsBlocked = [this](bool block) {
        ui->knobGain->blockSignals(block);
        ui->knobVolume->blockSignals(block);
        ui->knobBass->blockSignals(block);
        ui->knobMid->blockSignals(block);
        ui->knobTreble->blockSignals(block);
        ui->knobResonance->blockSignals(block);
        ui->knobPresence->blockSignals(block);
        ui->knobRevLevel->blockSignals(block);
        ui->knobDelLevel->blockSignals(block);
        ui->knobDelFeedback->blockSignals(block);
        ui->knobDelTime->blockSignals(block);
        ui->knobModRate->blockSignals(block);
        ui->knobModIntensity->blockSignals(block);

        ui->channelSelector->blockSignals(block);
        ui->modSelector->blockSignals(block);

        ui->btnBoost->blockSignals(block);
        ui->btnNoiseGate->blockSignals(block);
        ui->btnFxLoop->blockSignals(block);
        ui->btnReverbSwitch->blockSignals(block);
        ui->btnDelaySwitch->blockSignals(block);
        ui->btnModSwitch->blockSignals(block);
        m_powerSoakGroup->blockSignals(block);
    };

    if (!sendToAmp) setAllSignalsBlocked(true);

    // 1. Nom et Canal
    ui->presetDisplay->setText(p.name);
    int chIdx = p.channelIndex();
    ui->channelSelector->setValue(chIdx);
    m_lastChannelIndex = chIdx;

    // 2. Potentiomètres Préampli et Effets
    ui->knobGain->setValue(p.gain);
    ui->knobVolume->setValue(p.volume);
    ui->knobBass->setValue(p.bass);
    ui->knobMid->setValue(p.mid);
    ui->knobTreble->setValue(p.treble);
    ui->knobRevLevel->setValue(p.reverb);
    ui->knobDelLevel->setValue(p.delayLevel);
    ui->knobDelFeedback->setValue(p.delayFeedback);
    ui->knobDelTime->setValue(p.delayTime);
    ui->knobModIntensity->setValue(p.modIntensity);

    ui->valGain->setText(QString::number(p.gain));
    ui->valVolume->setText(QString::number(p.volume));
    ui->valBass->setText(QString::number(p.bass));
    ui->valMid->setText(QString::number(p.mid));
    ui->valTreble->setText(QString::number(p.treble));
    ui->valRevLevel->setText(QString::number(p.reverb));
    ui->valDelLevel->setText(QString::number(p.delayLevel));
    ui->valDelFeedback->setText(QString::number(p.delayFeedback));
    ui->valModIntensity->setText(QString::number(p.modIntensity));

    // 3. Modulation (Type + Rate)
    int mType = p.modulationTypeIndex();
    int mRate = p.modulationRate();
    ui->modSelector->setValue(mType);
    ui->knobModRate->setValue(mRate * 4);
    ui->valModRate->setText(QString::number(mRate));

    // 4. Power Amp EQ (Presence & Resonance)
    if (!m_globalPowerEq) {
        ui->knobResonance->setValue(p.resonance);
        ui->knobPresence->setValue(p.presence);
        ui->valResonance->setText(QString::number(p.resonance));
        ui->valPresence->setText(QString::number(p.presence));
    }

    // 5. Power Soak
    if (!m_globalPowerSoak) {
        if (auto *btn = m_powerSoakGroup->button(p.powerSoakIndex())) {
            btn->setChecked(true);
        }
    }

    // 6. Interrupteurs On/Off
    ui->btnBoost->setChecked(p.channelBoost != 0);
    ui->btnNoiseGate->setChecked(p.noiseGate != 0);
    ui->btnFxLoop->setChecked(p.fxLoop != 0);
    ui->btnReverbSwitch->setChecked(p.reverb > 0);
    ui->btnDelaySwitch->setChecked(p.delayLevel > 0);
    ui->btnModSwitch->setChecked(p.modIntensity > 0);

    if (p.delayLevel > 0)   m_lastMutesByte &= ~0x02; else m_lastMutesByte |= 0x02;
    if (p.reverb > 0)       m_lastMutesByte &= ~0x04; else m_lastMutesByte |= 0x04;
    if (p.modIntensity > 0) m_lastMutesByte &= ~0x08; else m_lastMutesByte |= 0x08;

    // 7. Delay Time en ms et synchronisation du BPM
    int delayMs = graphToDelayMs(p.delayTime);
    ui->valDelTime->setText(QString("%1<br>%2 ms").arg(p.delayTime).arg(delayMs));

    if (delayMs > 0) {
        ui->bpmDisplay->blockSignals(true);
        ui->bpmDisplay->setValue(std::clamp(static_cast<int>(std::round(60000.0 / delayMs)), 44, 1176));
        ui->bpmDisplay->blockSignals(false);
    }

    if (!sendToAmp) setAllSignalsBlocked(false);
    m_isApplyingPreset = false;
}

void MainWindow::updatePresetDisplay()
{
    int bank = (m_currentPreset / 4) + 1;
    int slotIdx = m_currentPreset % 4;
    const QString slotsStr = "ABCD";

    ui->presetNumber->setText(QString::number(m_currentPreset + 1));
    ui->presetBank->setText(QString("%1-%2").arg(bank).arg(slotsStr.at(slotIdx)));

    const auto &list = m_isComparingOriginal ? m_originalPresets : m_workingPresets;
    if (m_currentPreset >= 0 && m_currentPreset < list.size()) {
        ui->presetDisplay->setText(list.at(m_currentPreset).name);
    } else {
        ui->presetDisplay->setText(QString("Preset %1").arg(m_currentPreset + 1));
    }
}

void MainWindow::openPresetSelectorDialog()
{
    PresetSelectorDialog dlg(m_workingPresets, m_currentPreset, this);
    if (dlg.exec() == QDialog::Accepted) {
        int chosenPreset = dlg.selectedPresetIndex();
        if (chosenPreset >= 0 && chosenPreset != m_currentPreset) {
            switchToPreset(chosenPreset);
        }
    }
}

void MainWindow::setupShortcuts()
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);

    m_shortcuts["nextPreset"]  = settings.value("shortcuts/nextPreset", "Num++").toString();
    m_shortcuts["prevPreset"]  = settings.value("shortcuts/prevPreset", "Num+-").toString();
    m_shortcuts["presetList"]  = settings.value("shortcuts/presetList", "L").toString();
    m_shortcuts["tap"]         = settings.value("shortcuts/tap", "T").toString();
    m_shortcuts["chClean"]     = settings.value("shortcuts/chClean", "1").toString();
    m_shortcuts["chCrunch"]    = settings.value("shortcuts/chCrunch", "2").toString();
    m_shortcuts["chLead"]      = settings.value("shortcuts/chLead", "3").toString();
    m_shortcuts["chUltra"]     = settings.value("shortcuts/chUltra", "4").toString();
    m_shortcuts["gainUp"]      = settings.value("shortcuts/gainUp", "Right").toString();
    m_shortcuts["gainDown"]    = settings.value("shortcuts/gainDown", "Left").toString();
    m_shortcuts["volUp"]       = settings.value("shortcuts/volUp", "Up").toString();
    m_shortcuts["volDown"]     = settings.value("shortcuts/volDown", "Down").toString();
    m_shortcuts["boost"]       = settings.value("shortcuts/boost", "Space").toString();
    m_shortcuts["mute"]        = settings.value("shortcuts/mute", "M").toString();
    m_shortcuts["reverb"]      = settings.value("shortcuts/reverb", "R").toString();
    m_shortcuts["delay"]       = settings.value("shortcuts/delay", "D").toString();
    m_shortcuts["modulation"]  = settings.value("shortcuts/modulation", "O").toString();
    m_shortcuts["noiseGate"]   = settings.value("shortcuts/noiseGate", "G").toString();
    m_shortcuts["fxLoop"]      = settings.value("shortcuts/fxLoop", "F").toString();
    m_shortcuts["soakNext"]    = settings.value("shortcuts/soakNext", "P").toString();
    m_shortcuts["savePreset"]  = settings.value("shortcuts/savePreset", "Ctrl+S").toString();
    m_shortcuts["compare"]     = settings.value("shortcuts/compare", "C").toString();
    m_shortcuts["restoreOrig"] = settings.value("shortcuts/restoreOrig", "Ctrl+Z").toString();
    m_shortcuts["libEditor"]   = settings.value("shortcuts/libEditor", "E").toString();

    auto createBind = [this](const QString &key, auto callback, bool autoRepeat = false) {
        auto *sc = new QShortcut(this);
        sc->setContext(Qt::WindowShortcut);
        sc->setAutoRepeat(autoRepeat);
        connect(sc, &QShortcut::activated, this, callback);
        m_shortcutObjects[key] = sc;
    };

    createBind("nextPreset",  [this]() { if (!ui->presetDisplay->hasFocus()) ui->plusButton->click(); });
    createBind("prevPreset",  [this]() { if (!ui->presetDisplay->hasFocus()) ui->minusButton->click(); });
    createBind("presetList",  [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnPresetList->click(); });
    createBind("tap",         [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnTap->click(); });

    createBind("chClean",     [this]() { if (!ui->presetDisplay->hasFocus()) ui->channelSelector->setValue(0); });
    createBind("chCrunch",    [this]() { if (!ui->presetDisplay->hasFocus()) ui->channelSelector->setValue(1); });
    createBind("chLead",      [this]() { if (!ui->presetDisplay->hasFocus()) ui->channelSelector->setValue(2); });
    createBind("chUltra",     [this]() { if (!ui->presetDisplay->hasFocus()) ui->channelSelector->setValue(3); });

    createBind("gainUp",      [this]() { if (!ui->presetDisplay->hasFocus()) ui->knobGain->setValue(ui->knobGain->value() + 4); }, true);
    createBind("gainDown",    [this]() { if (!ui->presetDisplay->hasFocus()) ui->knobGain->setValue(ui->knobGain->value() - 4); }, true);
    createBind("volUp",       [this]() { if (!ui->presetDisplay->hasFocus()) ui->knobVolume->setValue(ui->knobVolume->value() + 4); }, true);
    createBind("volDown",     [this]() { if (!ui->presetDisplay->hasFocus()) ui->knobVolume->setValue(ui->knobVolume->value() - 4); }, true);

    createBind("boost",       [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnBoost->toggle(); });
    createBind("mute",        [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnMute->toggle(); });
    createBind("reverb",      [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnReverbSwitch->toggle(); });
    createBind("delay",       [this]() { if (!ui->presetDisplay->hasFocus()) { if (auto *b = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) b->toggle(); } });
    createBind("modulation",  [this]() { if (!ui->presetDisplay->hasFocus()) { if (auto *b = ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) b->toggle(); } });
    createBind("noiseGate",   [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnNoiseGate->toggle(); });
    createBind("fxLoop",      [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnFxLoop->toggle(); });

    createBind("soakNext",    [this]() {
        if (ui->presetDisplay->hasFocus()) return;
        int nextId = (m_powerSoakGroup->checkedId() + 1) % 5;
        if (auto *btn = m_powerSoakGroup->button(nextId)) btn->click();
    });

    createBind("savePreset",  [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnSave->click(); });
    createBind("compare",     [this]() { if (!ui->presetDisplay->hasFocus() && ui->btnCompare->isEnabled()) ui->btnCompare->click(); });
    createBind("restoreOrig", [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnRestoreOrig->click(); });
    createBind("libEditor",   [this]() { if (!ui->presetDisplay->hasFocus()) ui->btnLibEditor->click(); });

    applyShortcuts();
}

void MainWindow::applyShortcuts()
{
    for (auto it = m_shortcutObjects.begin(); it != m_shortcutObjects.end(); ++it) {
        QString raw = m_shortcuts.value(it.key());
        QList<QKeySequence> keyList;

        const QStringList parts = raw.split(',', Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            QString trimmed = part.trimmed();
            QKeySequence seq = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
            if (!seq.isEmpty()) keyList.append(seq);

            if (trimmed.contains("Num+", Qt::CaseInsensitive)) {
                QString noNum = trimmed;
                noNum.remove("Num+", Qt::CaseInsensitive);
                QKeySequence seqNoNum = QKeySequence::fromString(noNum.trimmed(), QKeySequence::PortableText);
                if (!seqNoNum.isEmpty() && !keyList.contains(seqNoNum)) keyList.append(seqNoNum);
            }
        }
        it.value()->setKeys(keyList);
    }
}

void MainWindow::openShortcutsDialog()
{
    ShortcutsDialog dlg(m_shortcuts, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_shortcuts = dlg.shortcuts();
        applyShortcuts();

        QSettings settings(settingsFilePath(), QSettings::IniFormat);
        for (auto it = m_shortcuts.begin(); it != m_shortcuts.end(); ++it) {
            settings.setValue("shortcuts/" + it.key(), it.value());
        }
        ui->midiLog->appendHtml("<font color='#45e28a'>⌨️ Keyboard shortcuts updated.</font>");
    }
}

void MainWindow::sendMidiSysExParam(int paramID, int value255)
{
    if (!m_midi || m_ignoreMidiFeedback) return;
    m_midi->sendParameter(paramID, value255);
}

void MainWindow::sendMidiProgramChange(int program)            { if (m_midi) m_midi->sendProgramChange(program); }
void MainWindow::sendSystemConfig()                            { if (m_midi) m_midi->sendSystemConfig(m_globalPowerSoak, m_globalPowerEq, m_lastMutesByte); }

void MainWindow::sendPresetToAmp(int slotIndex, const PresetData &p)
{
    if (!m_midi) return;
    int targetSlot = (slotIndex < 0) ? m_currentPreset : std::clamp(slotIndex, 0, 127);
    const PresetData &refPreset = (targetSlot < m_originalPresets.size()) ? m_originalPresets[targetSlot] : p;
    m_midi->sendPreset(slotIndex, p, refPreset, m_currentPreset);
}

void MainWindow::sendCurrentPresetToAmp()
{
    if (!m_midi || !m_midi->isConnected()) {
        QMessageBox::warning(this, "MIDI", "Please connect to the amplifier first.");
        return;
    }
    PresetData current = captureCurrentUiState();
    m_workingPresets[m_currentPreset] = current;
    sendPresetToAmp(m_currentPreset, current);
    ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>💾 [TX] Preset %1 (%2) saved to internal amp memory !</font>")
                                .arg(m_currentPreset + 1).arg(current.name));
}

void MainWindow::syncMutedEffectsToAmp()
{
    if (!m_midi || !m_midi->isConnected()) return;
    if (auto *btnMod = ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
        if (!btnMod->isChecked()) sendMidiSysExParam(52, 0);
    }
    if (auto *btnDel = ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
        if (!btnDel->isChecked()) sendMidiSysExParam(53, 0);
    }
    if (!ui->btnReverbSwitch->isChecked()) {
        sendMidiSysExParam(54, 0);
    }
}

void MainWindow::startFullBackup(bool askFilePath)
{
    if (!m_midi || !m_midi->isConnected()) {
        QMessageBox::warning(this, "MIDI", "Please connect to the amplifier first.");
        return;
    }
    ui->btnBackup->setEnabled(false);
    m_midi->startFullBackup(askFilePath);
}

void MainWindow::startFullRestore()
{
    if (!m_midi || !m_midi->isConnected()) {
        QMessageBox::warning(this, "MIDI", "Please connect to the amplifier first.");
        return;
    }
    QString sourceName = m_currentLibraryPath.startsWith(":/")
                             ? "Factory Bank"
                             : QFileInfo(m_currentLibraryPath).fileName();
    auto reply = QMessageBox::question(this, "Restore all 128 presets",
                                       QString("Warning: this action will overwrite all 128 internal presets of your amplifier with the \"%1\" data.\n\n"
                                               "Do you want to continue?").arg(sourceName),
                                       QMessageBox::Yes | QMessageBox::No);

    if (reply != QMessageBox::Yes) return;
    ui->btnRestore->setEnabled(false);
    ui->btnBackup->setEnabled(false);
    ui->midiLog->appendHtml(QString("⏳ Restoring '%1' to amplifier (ACK-synchronized)...").arg(sourceName));
    m_midi->startFullRestore(m_originalPresets);
}

void MainWindow::markPresetAsModified()
{
    if (m_isApplyingPreset) return;
    if (m_isComparingOriginal) {
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");
    }
    ui->lblCompStatus->setText("Original ○   Modified ●");
    ui->btnCompare->setEnabled(true);
}

bool MainWindow::promptSaveModifiedPreset(const QString &actionDescription)
{
    bool isModified = ui->lblCompStatus && ui->lblCompStatus->text().contains("Modified ●");
    if (!isModified) return true;

    PresetData modifiedData = m_isComparingOriginal ? currentWorkingPreset() : captureCurrentUiState();

    QMessageBox msg(this);
    msg.setWindowTitle("Unsaved Preset Changes");
    msg.setIcon(QMessageBox::Warning);
    msg.setText(QString("Preset #%1 (%2) has been modified.\nWhat would you like to do before %3?")
                    .arg(m_currentPreset + 1)
                    .arg(modifiedData.name, actionDescription));

    QPushButton *btnSave    = msg.addButton("Save", QMessageBox::AcceptRole);
    QPushButton *btnDiscard = msg.addButton("Discard Changes", QMessageBox::DestructiveRole);
    QPushButton *btnCancel  = msg.addButton("Cancel", QMessageBox::RejectRole);
    msg.setDefaultButton(btnSave);

    msg.exec();

    if (msg.clickedButton() == btnCancel || !msg.clickedButton()) {
        return false; // Action annulée
    }

    if (msg.clickedButton() == btnSave) {
        currentWorkingPreset() = modifiedData;
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");

        QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                 ? m_currentLibraryPath
                                 : (defaultLibraryDir() + "/backup_gm40.gm40");
        saveGm40File(targetFile);
        ui->btnCompare->setEnabled(false);

        if (m_midi && m_midi->isConnected()) {
            sendPresetToAmp(m_currentPreset, modifiedData);
            syncMutedEffectsToAmp();
            ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>💾 [SYNC] Preset %1 saved to Disk &amp; Amplifier.</font>")
                                        .arg(m_currentPreset + 1));
        }

    } else if (msg.clickedButton() == btnDiscard) {
        m_workingPresets[m_currentPreset] = m_originalPresets[m_currentPreset];
        m_isComparingOriginal = false;
        ui->btnCompare->setStyleSheet("");
        applyPresetToUi(m_workingPresets[m_currentPreset], false);
        ui->lblCompStatus->setText("Original ●   Modified ○");
        ui->btnCompare->setEnabled(false);
    }

    return true;
}

void MainWindow::switchToPreset(int targetPreset)
{
    if (targetPreset < 0 || targetPreset > 127 || targetPreset == m_currentPreset) return;

    bool isModified = ui->lblCompStatus->text().contains("Modified ●");
    if (isModified) {
        PresetData modifiedData = m_isComparingOriginal ? m_workingPresets[m_currentPreset] : captureCurrentUiState();

        QMessageBox msg(this);
        msg.setWindowTitle("Unsaved Preset Changes");
        msg.setIcon(QMessageBox::Warning);
        msg.setText(QString("Preset #%1 (%2) has been modified.\nWhat would you like to do before switching?")
                        .arg(m_currentPreset + 1)
                        .arg(modifiedData.name));

        QPushButton *btnSave    = msg.addButton("Save", QMessageBox::AcceptRole);
        QPushButton *btnDiscard = msg.addButton("Discard Changes", QMessageBox::DestructiveRole);
        QPushButton *btnCancel  = msg.addButton("Cancel", QMessageBox::RejectRole);
        msg.setDefaultButton(btnSave);

        msg.exec();

        if (msg.clickedButton() == btnCancel || !msg.clickedButton()) {
            return; // Reste sur le preset actuel
        }

        if (msg.clickedButton() == btnSave) {
            m_workingPresets[m_currentPreset] = modifiedData;
            QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                     ? m_currentLibraryPath
                                     : (defaultLibraryDir() + "/backup_gm40.gm40");
            saveGm40File(targetFile);
            ui->btnCompare->setEnabled(false);

            if (m_midi->isConnected()) {
                sendPresetToAmp(m_currentPreset, modifiedData);
                ui->midiLog->appendHtml(QString("<font color='#ff4d4d'>💾 [SYNC] Preset %1 saved to Disk &amp; Amplifier.</font>")
                                            .arg(m_currentPreset + 1));
            }
        } else if (msg.clickedButton() == btnDiscard) {
            m_workingPresets[m_currentPreset] = m_originalPresets[m_currentPreset];
        }
    }

    m_isComparingOriginal = false;
    ui->btnCompare->setStyleSheet("");
    m_currentPreset = targetPreset;

    updatePresetDisplay();
    applyPresetToUi(m_workingPresets[m_currentPreset], false);
    ui->lblCompStatus->setText("Original ●   Modified ○");
    ui->btnCompare->setEnabled(false);
    sendMidiProgramChange(m_currentPreset);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    bool isModified = ui->lblCompStatus && ui->lblCompStatus->text().contains("Modified ●");
    if (isModified) {
        PresetData modifiedData = m_isComparingOriginal ? currentWorkingPreset() : captureCurrentUiState();

        QMessageBox msg(this);
        msg.setWindowTitle("Unsaved Preset Changes");
        msg.setIcon(QMessageBox::Warning);
        msg.setText(QString("Preset #%1 (%2) has been modified.\nWhat would you like to do before quitting?")
                        .arg(m_currentPreset + 1)
                        .arg(modifiedData.name));

        QPushButton *btnSave    = msg.addButton("Save", QMessageBox::AcceptRole);
        msg.addButton("Discard Changes", QMessageBox::DestructiveRole);
        QPushButton *btnCancel  = msg.addButton("Cancel", QMessageBox::RejectRole);
        msg.setDefaultButton(btnSave);

        msg.exec();

        if (msg.clickedButton() == btnCancel || !msg.clickedButton()) {
            event->ignore();
            return;
        }

        if (msg.clickedButton() == btnSave) {
            currentWorkingPreset() = modifiedData;
            QString targetFile = (!m_currentLibraryPath.isEmpty() && !m_currentLibraryPath.startsWith(":/"))
                                     ? m_currentLibraryPath
                                     : (defaultLibraryDir() + "/backup_gm40.gm40");
            saveGm40File(targetFile);
            if (m_midi && m_midi->isConnected()) {
                sendPresetToAmp(m_currentPreset, modifiedData);
            }
        }
    }

    disconnectMidi();
    event->accept();
}

void MainWindow::computeChannelCompensation(int compPct, bool wasHighGain, bool isHighGain,
                                            bool &hasRef, bool &refWasHighGain, int &refGain, int &refVolume,
                                            int &gain, int &volume)
{
    if (compPct <= 0 || wasHighGain == isHighGain) return;

    int pct   = std::clamp(compPct, 0, 80);
    int scale = 100 - pct;

    if (!hasRef) {
        hasRef = true;
        refWasHighGain = wasHighGain;
        refGain = gain;
        refVolume = volume;
    }

    if (isHighGain == refWasHighGain) {
        gain = refGain;
        volume = refVolume;
    } else if (!refWasHighGain && isHighGain) {
        volume = std::clamp((refVolume * scale + 50) / 100, 0, 255);
        gain   = std::clamp((refGain   * scale + 50) / 100, 0, 255);
    } else {
        volume = std::clamp((refVolume * 100 + scale / 2) / scale, 0, 255);
        gain   = std::clamp((refGain   * 100 + scale / 2) / scale, 0, 255);
    }
}
