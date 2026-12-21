#include "gm40midicontroller.h"
#include <algorithm>
#include <cmath>

typedef QVector<PresetData> PresetList;

Gm40MidiController::Gm40MidiController(QObject *parent)
    : QObject(parent)
{
    m_uptimeTimer.start();

    connect(&m_pollTimer, &QTimer::timeout, this, &Gm40MidiController::readMidi);

    // Regroupement des mouvements rapides de potentiomètres (18 ms)
    m_paramThrottleTimer.setSingleShot(true);
    connect(&m_paramThrottleTimer, &QTimer::timeout, this, &Gm40MidiController::flushPendingParameter);

    // Surveillance du débranchement USB/MIDI à chaud (1 s)
    connect(&m_portWatchdogTimer, &QTimer::timeout, this, [this]() {
        if (!m_seq || m_inClient < 0 || m_outClient < 0) return;

        snd_seq_port_info_t *pInfo;
        snd_seq_port_info_alloca(&pInfo);

        bool inAlive  = (snd_seq_get_any_port_info(m_seq, m_inClient, m_inPort, pInfo) >= 0);
        bool outAlive = (snd_seq_get_any_port_info(m_seq, m_outClient, m_outPort, pInfo) >= 0);

        if (!inAlive || !outAlive) {
            emit logMessage("<font color='#ff4d4d'>❌ Hardware MIDI interface disconnected or powered off.</font>");
            disconnectPorts();
        }
    });

    // Interroge discrètement l'ampli toutes les 2s tant qu'il n'a pas répondu (détection à l'allumage)
    connect(&m_ampPollTimer, &QTimer::timeout, this, [this]() {
        if (!m_seq || m_isAmpSynced) {
            m_ampPollTimer.stop();
            return;
        }
        const unsigned char reqConfig[] = {
            0xF0, 0x00, 0x20, 0x44, 0x00, 0x10, 0x00, 0x09, 0x00, 0x10, 0x1D, 0xF7
        };
        sendRawSysEx(reqConfig, sizeof(reqConfig));
    });

    // Timeout de sécurité si une trame SysEx reste incomplète (> 500 ms sans 0xF7)
    m_sysexRxTimeoutTimer.setSingleShot(true);
    connect(&m_sysexRxTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_sysexRxBuffer.isEmpty()) {
            emit logMessage(QString("<font color='#ffb52c'>⚠️ Incomplete SysEx frame discarded (%1 bytes timeout).</font>")
                                .arg(m_sysexRxBuffer.size()));
            m_sysexRxBuffer.clear();
        }
    });

    m_backupTimeoutTimer.setSingleShot(true);
    connect(&m_backupTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_isBackingUp) return;
        m_isBackingUp = false;
        emit logMessage("<font color='#ff4d4d'>❌ Backup failed: timeout waiting for 4108-byte dump from amplifier.</font>");
        emit fullBackupFailed("The amplifier did not respond.\nPlease ensure it is powered on and both MIDI IN and OUT cables are connected.",
                              m_backupAskFilePath);
    });

    // Restore avec limite de 3 tentatives par preset
    connect(&m_restoreTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_isRestoring || !m_seq || m_restoreIndex >= m_restoreQueue.size()) {
            m_restoreTimeoutTimer.stop();
            return;
        }

        m_restoreRetries++;
        if (m_restoreRetries > MAX_RESTORE_RETRIES) {
            abortRestore(QString("Restore aborted on Preset #%1 after %2 retries (no ACK from amplifier).")
                             .arg(m_restoreIndex + 1)
                             .arg(MAX_RESTORE_RETRIES));
            return;
        }

        const PresetData &p = m_restoreQueue[m_restoreIndex];
        sendPreset(m_restoreIndex, p, p, m_restoreIndex);
        if (!m_seq) {
            abortRestore(restoreDisconnectedReason(m_restoreIndex + 1));
        }
    });
}

Gm40MidiController::~Gm40MidiController()
{
    blockSignals(true);
    disconnectPorts();
}


unsigned char Gm40MidiController::computeChecksum(const unsigned char *data, int startIdx, int endIdx)
{
    unsigned char xorSum = 0x14;
    for (int i = startIdx; i <= endIdx; ++i) {
        xorSum ^= data[i];
    }
    return xorSum & 0x7F;
}

bool Gm40MidiController::verifySysExChecksum(const unsigned char *data, unsigned int len)
{
    if (len == 12 && data[9] == 0x4F) {
        return true;
    }
    if (len < 13) return false;
    unsigned char expected = computeChecksum(data, 4, static_cast<int>(len) - 3);
    unsigned char received = data[len - 2];
    return expected == received;
}

Gm40MidiController::AvailablePorts Gm40MidiController::scanPorts()
{
    AvailablePorts result;
    snd_seq_t *scanner = nullptr;
    if (snd_seq_open(&scanner, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0) {
        return result;
    }

    snd_seq_client_info_t *clientInfo;
    snd_seq_port_info_t *portInfo;
    snd_seq_client_info_alloca(&clientInfo);
    snd_seq_port_info_alloca(&portInfo);
    snd_seq_client_info_set_client(clientInfo, -1);

    while (snd_seq_query_next_client(scanner, clientInfo) >= 0) {
        int client = snd_seq_client_info_get_client(clientInfo);
        snd_seq_port_info_set_client(portInfo, client);
        snd_seq_port_info_set_port(portInfo, -1);

        while (snd_seq_query_next_port(scanner, portInfo) >= 0) {
            int port = snd_seq_port_info_get_port(portInfo);
            unsigned int caps = snd_seq_port_info_get_capability(portInfo);
            QString name = QString("%1:%2 — %3").arg(client).arg(port).arg(snd_seq_port_info_get_name(portInfo));
            QString id = QString("%1:%2").arg(client).arg(port);

            if ((caps & SND_SEQ_PORT_CAP_READ) && !(caps & SND_SEQ_PORT_CAP_SUBS_READ && client == snd_seq_client_id(scanner))) {
                result.inputs.append({name, id});
            }
            if ((caps & SND_SEQ_PORT_CAP_WRITE) && !(caps & SND_SEQ_PORT_CAP_SUBS_WRITE && client == snd_seq_client_id(scanner))) {
                result.outputs.append({name, id});
            }
        }
    }
    snd_seq_close(scanner);
    return result;
}

bool Gm40MidiController::parsePort(const QString &value, int &client, int &port)
{
    if (value.isEmpty()) return false;
    const QStringList parts = value.split(':');
    if (parts.size() != 2) return false;
    bool ok1 = false, ok2 = false;
    client = parts.at(0).toInt(&ok1);
    port = parts.at(1).toInt(&ok2);
    return ok1 && ok2;
}

bool Gm40MidiController::connectPorts(const QString &inPortId, const QString &outPortId)
{
    if (m_seq) return true;

    if (snd_seq_open(&m_seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) {
        m_seq = nullptr;
        emit logMessage("<font color='#ff4d4d'>❌ Unable to open ALSA MIDI subsystem.</font>");
        return false;
    }

    snd_seq_set_input_buffer_size(m_seq, 16384);
    snd_seq_set_client_name(m_seq, "GM40 Remote");

    m_localPort = snd_seq_create_simple_port(m_seq, "GM40 MIDI",
                                             SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE |
                                                 SND_SEQ_PORT_CAP_READ  | SND_SEQ_PORT_CAP_SUBS_READ,
                                             SND_SEQ_PORT_TYPE_APPLICATION);
    if (m_localPort < 0) {
        snd_seq_close(m_seq);
        m_seq = nullptr;
        emit logMessage("<font color='#ff4d4d'>❌ Unable to create virtual ALSA MIDI port.</font>");
        return false;
    }

    int inClient, inPort, outClient, outPort;
    if (!parsePort(inPortId, inClient, inPort) || !parsePort(outPortId, outClient, outPort)) {
        emit logMessage("<font color='#ff4d4d'>❌ Invalid MIDI port format.</font>");
        disconnectPorts();
        return false;
    }

    if (snd_seq_connect_from(m_seq, m_localPort, inClient, inPort) < 0 ||
        snd_seq_connect_to(m_seq, m_localPort, outClient, outPort) < 0) {
        emit logMessage("<font color='#ff4d4d'>❌ Hardware routing error: please check MIDI cables.</font>");
        disconnectPorts();
        return false;
    }

    m_inClient = inClient;
    m_inPort = inPort;
    m_outClient = outClient;
    m_outPort = outPort;

    m_sysexRxBuffer.clear();
    m_isAmpSynced = false;
    m_pollTimer.start(10);
    m_ampPollTimer.start(2000);
    m_portWatchdogTimer.start(1000);
    emit logMessage("<font color='#45e28a'>🟢 MIDI connection established with hardware interface.</font>");
    emit connectionStateChanged(true);
    return true;
}

void Gm40MidiController::disconnectPorts()
{
    m_portWatchdogTimer.stop();
    m_inClient = -1;
    m_inPort = -1;
    m_outClient = -1;
    m_outPort = -1;

    m_ampPollTimer.stop();
    m_isAmpSynced = false;
    m_paramThrottleTimer.stop();
    m_pendingParamId = -1;
    m_pendingParamVal = -1;
    m_lastParamTxMs.clear();
    m_pollTimer.stop();
    m_sysexRxTimeoutTimer.stop();
    m_backupTimeoutTimer.stop();
    m_restoreTimeoutTimer.stop();
    m_sysexRxBuffer.clear();

    bool wasBackingUp = m_isBackingUp;
    bool backupAskPath = m_backupAskFilePath;
    bool wasRestoring = m_isRestoring;
    int restoreSlot = m_restoreIndex + 1;

    m_isBackingUp = false;
    m_isRestoring = false;

    bool wasConnected = (m_seq != nullptr);
    if (m_seq) {
        snd_seq_close(m_seq);
        m_seq = nullptr;
    }
    m_localPort = -1;

    if (wasConnected) {
        emit logMessage("<font color='#ffb52c'>🟡 MIDI disconnected.</font>");
        emit connectionStateChanged(false);
    }

    if (wasBackingUp) {
        emit logMessage("<font color='#ff4d4d'>❌ Backup aborted: MIDI disconnected.</font>");
        emit fullBackupFailed("Backup aborted: MIDI disconnected.", backupAskPath);
    }
    if (wasRestoring) {
        QString reason = restoreDisconnectedReason(restoreSlot);
        emit logMessage(QString("<font color='#ff4d4d'>❌ %1</font>").arg(reason));
        emit fullRestoreFailed(reason);
    }
}


bool Gm40MidiController::outputAlsaEvent(snd_seq_event_t &ev, const char *contextLabel)
{
    if (!m_seq) return false;

    // Étape 1 : Insérer l'événement dans le tampon ALSA (réessai uniquement si non accepté)
    int err = 0;
    bool queued = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        err = snd_seq_event_output(m_seq, &ev);
        if (err >= 0) {
            queued = true;
            break;
        }
        if (err != -EAGAIN) break;
        snd_seq_drain_output(m_seq);
    }

    if (!queued) {
        emit logMessage(QString("<font color='#ff4d4d'>❌ ALSA MIDI %1 queue error: %2</font>")
                            .arg(contextLabel, QString::fromLocal8Bit(snd_strerror(err))));
        if (err != -EAGAIN) disconnectPorts();
        return false;
    }

    // Étape 2 : Vider le tampon vers le matériel sans jamais réinsérer l'événement déjà accepté
    for (int attempt = 0; attempt < 3; ++attempt) {
        err = snd_seq_drain_output(m_seq);
        if (err >= 0) return true;
        if (err != -EAGAIN) break;
    }

    if (err == -EAGAIN) {
        // L'événement est déjà en file ALSA et partira au prochain cycle
        return true;
    }

    emit logMessage(QString("<font color='#ff4d4d'>❌ ALSA MIDI %1 drain error: %2</font>")
                        .arg(contextLabel, QString::fromLocal8Bit(snd_strerror(err))));
    disconnectPorts();
    return false;
}

bool Gm40MidiController::sendRawSysEx(const unsigned char *bytes, size_t size)
{
    if (!m_seq) return false;
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, m_localPort);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_sysex(&ev, size, const_cast<unsigned char*>(bytes));
    return outputAlsaEvent(ev, "SysEx");
}

void Gm40MidiController::sendParameter(int paramId, int value255)
{
    if (!m_seq) return;

    int clamped = std::clamp(value255, 0, 255);

    if (m_pendingParamId != -1 && m_pendingParamId != paramId) {
        flushPendingParameter();
    }

    m_pendingParamId = paramId;
    m_pendingParamVal = clamped;
    m_lastParamTxMs[paramId] = m_uptimeTimer.elapsed();

    if (!m_paramThrottleTimer.isActive()) {
        m_paramThrottleTimer.start(18);
    }
}

void Gm40MidiController::flushPendingParameter()
{
    if (!m_seq || m_pendingParamId < 0) return;

    int paramId = m_pendingParamId;
    int clamped = m_pendingParamVal;
    m_pendingParamId = -1;
    m_pendingParamVal = -1;

    unsigned char msb = static_cast<unsigned char>((clamped >> 7) & 0x7F);
    unsigned char lsb = static_cast<unsigned char>(clamped & 0x7F);

    unsigned char sysex[15] = {
        0xF0, 0x00, 0x20, 0x44,
        0x00, 0x10, 0x00, 0x09, 0x00, 0x04,
        static_cast<unsigned char>(paramId & 0x7F),
        msb,
        lsb,
        0x00,
        0xF7
    };
    sysex[13] = computeChecksum(sysex, 4, 12);

    m_lastParamTxMs[paramId] = m_uptimeTimer.elapsed();
    sendRawSysEx(sysex, sizeof(sysex));

    emit logMessage(QString("<font color='#ff4d4d'>📤 [TX] %1</font>")
                        .arg(formatSysExLog(paramId, clamped)));
}

void Gm40MidiController::sendProgramChange(int program)
{
    if (!m_seq) return;
    flushPendingParameter();

    int outChannel = (m_midiChannel == -1) ? 0 : m_midiChannel;

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, m_localPort);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_pgmchange(&ev, outChannel, program);

    if (!outputAlsaEvent(ev, "Program Change")) return;

    QString chLog = (m_midiChannel == -1) ? "OMNI (Ch.1)" : QString("Ch.%1").arg(m_midiChannel + 1);
    emit logMessage(QString("<font color='#ff4d4d'>📤 [TX %1] Program Change -> %2</font>")
                        .arg(chLog)
                        .arg(program + 1));
}

void Gm40MidiController::sendSystemConfig(bool globalSoak, bool globalEq, int mutesByte)
{
    if (!m_seq) return;
    flushPendingParameter();

    m_globalPowerSoak = globalSoak;
    m_globalPowerEq = globalEq;

    unsigned char globalFlags = 0;
    if (!globalSoak) globalFlags |= 0x01;
    if (!globalEq)   globalFlags |= 0x02;

    unsigned char sysex[14] = {
        0xF0, 0x00, 0x20, 0x44,
        0x00, 0x10, 0x00, 0x09, 0x00, 0x50,
        globalFlags,
        static_cast<unsigned char>(mutesByte & 0x7F),
        0x00,
        0xF7
    };
    sysex[12] = computeChecksum(sysex, 4, 11);

    sendRawSysEx(sysex, sizeof(sysex));
}

bool Gm40MidiController::sendPreset(int slotIndex, const PresetData &p, const PresetData &refPreset, int currentPresetFallback)
{
    if (!m_seq) return false;
    flushPendingParameter();

    bool isEditBuffer = (slotIndex < 0);
    int targetSlot = isEditBuffer ? currentPresetFallback : std::clamp(slotIndex, 0, 127);

    int finalResonance = m_globalPowerEq   ? refPreset.resonance : p.resonance;
    int finalPresence  = m_globalPowerEq   ? refPreset.presence  : p.presence;
    int finalPowerSoak = m_globalPowerSoak ? refPreset.powerSoak : p.powerSoak;

    QByteArray sysex;
    sysex.reserve(47);

    sysex.append(char(0xF0));
    sysex.append(char(0x00));
    sysex.append(char(0x20));
    sysex.append(char(0x44));
    sysex.append(char(0x00));
    sysex.append(char(0x10));
    sysex.append(char(0x00));
    sysex.append(char(0x09));
    sysex.append(char(0x00));
    sysex.append(char(0x40));

    if (isEditBuffer) {
        sysex.append(char(0x7F));
        sysex.append(char(0x7F));
        sysex.append(char(0x00));
    } else {
        sysex.append(char(0x00));
        sysex.append(char(0x00));
        sysex.append(char(targetSlot));
    }

    auto append14Bit = [&](int val) {
        int clamped = std::clamp(val, 0, 255);
        sysex.append(char((clamped >> 7) & 0x7F));
        sysex.append(char(clamped & 0x7F));
    };

    append14Bit(p.gain);
    append14Bit(p.bass);
    append14Bit(p.mid);
    append14Bit(p.volume);
    append14Bit(p.treble);
    append14Bit(finalResonance);
    append14Bit(finalPresence);
    append14Bit(p.reverb);
    append14Bit(p.delayLevel);
    append14Bit(p.delayTime);
    append14Bit(p.delayFeedback);
    append14Bit(p.modIntensity);
    append14Bit(p.modType);

    sysex.append(char(0x00));
    sysex.append(char(0x00));
    sysex.append(char(0x00));
    sysex.append(char(0x00));

    sysex.append((p.noiseGate != 0) ? char(0x01) : char(0x00));

    int chIdx   = p.channelIndex();
    int boost   = (p.channelBoost != 0) ? 4 : 0;
    int fxLoop  = (p.fxLoop != 0) ? 8 : 0;
    int soakId  = std::clamp(int(std::round(finalPowerSoak / 31.0)), 0, 4);
    sysex.append(char(chIdx + boost + fxLoop + (soakId * 16)));

    unsigned char cs = computeChecksum(reinterpret_cast<const unsigned char*>(sysex.constData()), 4, 44);
    sysex.append(char(cs));
    sysex.append(char(0xF7));

    return sendRawSysEx(reinterpret_cast<const unsigned char*>(sysex.constData()), size_t(sysex.size()));
}
void Gm40MidiController::requestAmpState()
{
    if (!m_seq || isBusy()) return;
    flushPendingParameter();

    const unsigned char reqConfig[] = {
        0xF0, 0x00, 0x20, 0x44, 0x00, 0x10, 0x00, 0x09, 0x00, 0x10, 0x1D, 0xF7
    };
    sendRawSysEx(reqConfig, sizeof(reqConfig));

    QTimer::singleShot(150, this, [this]() {
        if (!m_seq || isBusy()) return;
        const unsigned char reqEditBuffer[] = {
            0xF0, 0x00, 0x20, 0x44, 0x00, 0x10, 0x00, 0x09, 0x00, 0x00, 0x7F, 0x7F, 0x00, 0x0D, 0xF7
        };
        sendRawSysEx(reqEditBuffer, sizeof(reqEditBuffer));
    });

    emit logMessage("<font color='#45e28a'>🔄 Sync request sent (Config 0x10 + Edit Buffer 0x00)...</font>");
}

void Gm40MidiController::startFullBackup(bool askFilePath)
{
    if (!m_seq || isBusy()) return;
    flushPendingParameter();

    m_isBackingUp = true;
    m_backupAskFilePath = askFilePath;
    m_sysexRxBuffer.clear();
    emit logMessage("<font color='#ffb52c'>⏳ Requesting full 128-preset dump from amplifier (4108 bytes)...</font>");

    const unsigned char reqAllPresets[12] = {
        0xF0, 0x00, 0x20, 0x44,
        0x00, 0x10, 0x00, 0x09, 0x00, 0x01,
        0x0C,
        0xF7
    };
    sendRawSysEx(reqAllPresets, sizeof(reqAllPresets));
    m_backupTimeoutTimer.start(4000);
}

void Gm40MidiController::abortRestore(const QString &reason)
{
    if (!m_isRestoring) return;
    m_isRestoring = false;
    m_restoreTimeoutTimer.stop();
    emit logMessage(QString("<font color='#ff4d4d'>❌ %1</font>").arg(reason));
    emit fullRestoreFailed(reason);
}


void Gm40MidiController::startFullRestore(const PresetList &presets)
{
    if (!m_seq || isBusy() || presets.size() < 128) return;
    flushPendingParameter();

    m_restoreQueue = presets;
    m_isRestoring = true;
    m_restoreIndex = 0;
    m_restoreRetries = 0;
    emit restoreProgress(1, 128);

    sendPreset(0, m_restoreQueue[0], m_restoreQueue[0], 0);
    if (!m_seq) {
        abortRestore(restoreDisconnectedReason(m_restoreIndex + 1));
        return;
    }
    m_restoreTimeoutTimer.start(1000);
}

void Gm40MidiController::forceRestoreStartForTest(const QVector<PresetData> &presets)
{
    if (presets.size() < 128) return;
    m_restoreQueue = presets;
    m_isRestoring = true;
    m_restoreIndex = 0;
    m_restoreRetries = 0;
    emit restoreProgress(1, 128);
}

void Gm40MidiController::processIncomingSysEx(const QByteArray &frame)
{
    const unsigned char *data = reinterpret_cast<const unsigned char *>(frame.constData());
    unsigned int len = static_cast<unsigned int>(frame.size());

    if (len < 12 || data[0] != 0xF0 || data[1] != 0x00 || data[2] != 0x20 || data[3] != 0x44 || data[7] == 0x09) {
        return;
    }

    if (!verifySysExChecksum(data, len)) {
        emit logMessage(QString("<font color='#ffb52c'>⚠️ Invalid SysEx XOR checksum ignored (%1 bytes).</font>").arg(len));
        return;
    }

    emit ampSynced();

    if (!m_isAmpSynced) {
        m_isAmpSynced = true;
        m_ampPollTimer.stop();
        if (len != 47 && !m_isBackingUp && !m_isRestoring) {
            QTimer::singleShot(100, this, &Gm40MidiController::requestAmpState);
        }
    }

    if (len == 15 && data[9] == 0x04) {
        int paramId = data[10];
        if (m_pendingParamId == paramId) {
            return;
        }
        if (m_lastParamTxMs.contains(paramId) && (m_uptimeTimer.elapsed() - m_lastParamTxMs.value(paramId)) < 250) {
            return;
        }
    }
    if (data[9] == 0x41 && len >= 4108) {
        m_backupTimeoutTimer.stop();
        m_isBackingUp = false;

        auto read14BitAt = [&](int idx) -> int {
            return std::clamp((data[idx] * 128) + data[idx + 1], 0, 255);
        };

        PresetList dumped(128);
        int soakValues[] = {0, 32, 64, 96, 124};
        int startIndex = 10;

        for (int i = 0; i < 128; ++i) {
            PresetData &p = dumped[i];
            p.number        = i + 1;
            p.gain          = read14BitAt(startIndex);
            p.bass          = read14BitAt(startIndex + 2);
            p.mid           = read14BitAt(startIndex + 4);
            p.volume        = read14BitAt(startIndex + 6);
            p.treble        = read14BitAt(startIndex + 8);
            p.resonance     = read14BitAt(startIndex + 10);
            p.presence      = read14BitAt(startIndex + 12);
            p.reverb        = read14BitAt(startIndex + 14);
            p.delayLevel    = read14BitAt(startIndex + 16);
            p.delayTime     = read14BitAt(startIndex + 18);
            p.delayFeedback = read14BitAt(startIndex + 20);
            p.modIntensity  = read14BitAt(startIndex + 22);
            p.modType       = read14BitAt(startIndex + 24);

            int qqByte      = data[startIndex + 30];
            int rrByte      = data[startIndex + 31];
            p.noiseGate     = ((qqByte % 2) != 0) ? 127 : 0;
            p.channelType   = std::clamp(rrByte % 4, 0, 3) * 42;
            p.channelBoost  = (((rrByte / 4) % 2) != 0) ? 127 : 0;
            p.fxLoop        = (((rrByte / 8) % 2) != 0) ? 127 : 0;
            int soakId      = std::clamp((rrByte / 16) % 8, 0, 4);
            p.powerSoak     = soakValues[soakId];

            startIndex += 32;
        }

        emit logMessage("<font color='#45e28a'>✅ Full dump complete: all 128/128 presets retrieved in a single SysEx block!</font>");
        emit fullBackupCompleted(dumped, m_backupAskFilePath);
    }
    else if (data[9] == 0x4F && len >= 12) {
        if (m_isRestoring) {
            if (data[10] == 0x7F) {
                m_restoreIndex++;
                m_restoreRetries = 0;

                if (m_restoreIndex < 128) {
                    emit restoreProgress(m_restoreIndex + 1, 128);
                    const PresetData &p = m_restoreQueue[m_restoreIndex];
                    if (m_seq) {
                        sendPreset(m_restoreIndex, p, p, m_restoreIndex);
                        if (!m_seq) {
                            abortRestore(restoreDisconnectedReason(m_restoreIndex + 1));
                            return;
                        }
                        m_restoreTimeoutTimer.start(1000);
                    }
                } else {
                    m_isRestoring = false;
                    m_restoreTimeoutTimer.stop();
                    emit logMessage("<font color='#45e28a'>✅ Restore complete: all 128 presets verified &amp; written to amplifier!</font>");
                    emit fullRestoreCompleted();
                }
            } else {
                m_restoreRetries++;
                if (m_restoreRetries > MAX_RESTORE_RETRIES) {
                    abortRestore(QString("Restore failed: amplifier returned NAK on Preset #%1 (%2 retries).")
                                     .arg(m_restoreIndex + 1)
                                     .arg(MAX_RESTORE_RETRIES));
                } else {
                    const PresetData &p = m_restoreQueue[m_restoreIndex];
                    if (m_seq) {
                        sendPreset(m_restoreIndex, p, p, m_restoreIndex);
                        if (!m_seq) {
                            abortRestore(restoreDisconnectedReason(m_restoreIndex + 1));
                            return;
                        }
                        m_restoreTimeoutTimer.start(1000);
                    }
                }
            }
        }
    }
    else if (len == 15) {
        int paramId = data[10];
        int graphVal = (data[11] * 128) + data[12];
        emit logMessage(QString("<font color='#45e28a'>📥 [RX] %1</font>")
                            .arg(formatSysExLog(paramId, graphVal)));
        emit parameterReceived(paramId, graphVal);
    }
    else if (len >= 14 && data[9] == 0x50) {
        int globalFlags = data[10];
        bool globalSoak = (globalFlags & 0x01) == 0;
        bool globalEq   = (globalFlags & 0x02) == 0;
        int mutesByte   = data[11];
        emit logMessage("<font color='#45e28a'>📥 [RX] Amplifier system configuration synchronized.</font>");
        emit systemConfigReceived(globalSoak, globalEq, mutesByte);
    }
    else if (len == 47) {
        bool isEditBuffer = (data[10] == 0x7F && data[11] == 0x7F);
        int slotNumber = std::clamp(int(data[12]), 0, 127);
        emit singlePresetDumpReceived(frame, isEditBuffer, slotNumber);
    }
}

void Gm40MidiController::readMidi()
{
    if (!m_seq) return;

    snd_seq_event_t *event = nullptr;
    while (snd_seq_event_input(m_seq, &event) >= 0) {
        if (!event) break;

        if (event->type == SND_SEQ_EVENT_PGMCHANGE) {
            if (m_midiChannel != -1 && event->data.control.channel != m_midiChannel) {
                snd_seq_free_event(event);
                continue;
            }
            int pgm = std::clamp(int(event->data.control.value), 0, 127);
            emit programChangeReceived(pgm);
        }
        else if (event->type == SND_SEQ_EVENT_SYSEX || (event->flags & SND_SEQ_EVENT_LENGTH_MASK) == SND_SEQ_EVENT_LENGTH_VARIABLE) {
            const char *chunk = reinterpret_cast<const char *>(event->data.ext.ptr);
            unsigned int chunkLen = event->data.ext.len;

            if (chunk && chunkLen > 0) {
                if (static_cast<unsigned char>(chunk[0]) == 0xF0) {
                    m_sysexRxBuffer.clear();
                }
                if (m_sysexRxBuffer.size() + static_cast<int>(chunkLen) > MAX_SYSEX_BUFFER_SIZE) {
                    emit logMessage("<font color='#ff4d4d'>❌ SysEx buffer overflow (> 8192 bytes): frame dropped.</font>");
                    m_sysexRxBuffer.clear();
                    m_sysexRxTimeoutTimer.stop();
                    snd_seq_free_event(event);
                    continue;
                }
                m_sysexRxBuffer.append(chunk, int(chunkLen));
                m_sysexRxTimeoutTimer.start(500);
            }

            if (m_sysexRxBuffer.isEmpty() || static_cast<unsigned char>(m_sysexRxBuffer.back()) != 0xF7) {
                snd_seq_free_event(event);
                continue;
            }

            m_sysexRxTimeoutTimer.stop();
            processIncomingSysEx(m_sysexRxBuffer);
            m_sysexRxBuffer.clear();
        }
        snd_seq_free_event(event);
    }
}

QString Gm40MidiController::formatSysExLog(int paramID, int value255) const
{
    const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};
    const QStringList modTypes = {"Chorus", "Flanger", "Phaser", "Tremolo"};
    const QStringList soakLevels = {"No Speaker", "1W", "5W", "20W", "40W"};

    switch (paramID) {
    case 56: return QString("Gain -> %1").arg(value255);
    case 57: return QString("Volume -> %1").arg(value255);
    case 21: return QString("Bass -> %1").arg(value255);
    case 22: return QString("Mid -> %1").arg(value255);
    case 23: return QString("Treble -> %1").arg(value255);
    case 24: return QString("Resonance -> %1").arg(value255);
    case 25: return QString("Presence -> %1").arg(value255);
    case 29: return QString("Reverb Level -> %1").arg(value255);
    case 28: return QString("Delay Level -> %1").arg(value255);
    case 27: return QString("Delay Feedback -> %1").arg(value255);
    case 4:  return QString("Delay Time -> %1 (%2 ms)").arg(value255).arg(graphToDelayMs(value255));
    case 1:  return QString("Modulation Intensity -> %1").arg(value255);
    case 12: {
        int type = std::clamp(value255 / 64, 0, 3);
        int rate = (value255 == 255) ? 63 : (value255 % 64);
        return QString("Modulation -> %1 (Rate: %2)").arg(modTypes.at(type)).arg(rate);
    }
    case 31: {
        int chIdx = std::clamp(int(std::round(value255 / 42.0)), 0, 3);
        return QString("Channel -> %1").arg(channels.at(chIdx));
    }
    case 30: {
        int soakIdx = std::clamp(int(std::round(value255 / 31.0)), 0, 4);
        return QString("Power Soak -> %1").arg(soakLevels.at(soakIdx));
    }
    case 64: return QString("Boost -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 63: return QString("Noise Gate -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 54: return QString("Reverb -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 55: return QString("FX Loop -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 52: return QString("Modulation -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 53: return QString("Delay -> %1").arg(value255 != 0 ? "ON" : "OFF");
    case 9:  return QString("Global Mute -> %1").arg(value255 != 0 ? "ON" : "OFF");
    default: return QString("Parameter #%1 -> %2").arg(paramID).arg(value255);
    }
}

