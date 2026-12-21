#ifndef GM40MIDICONTROLLER_H
#define GM40MIDICONTROLLER_H

#include <QObject>
#include <QTimer>
#include <QElapsedTimer>
#include <QByteArray>
#include <QVector>
#include <QMap>
#include <QString>
#include <alsa/asoundlib.h>

#include "presetdata.h"

class Gm40MidiController : public QObject
{
    Q_OBJECT

public:
    explicit Gm40MidiController(QObject *parent = nullptr);
    ~Gm40MidiController() override;

    struct MidiPortInfo {
        QString displayName;
        QString portId;
    };

    struct AvailablePorts {
        QVector<MidiPortInfo> inputs;
        QVector<MidiPortInfo> outputs;
    };

    static AvailablePorts scanPorts();
    static unsigned char computeChecksum(const unsigned char *data, int startIdx, int endIdx);
    static bool verifySysExChecksum(const unsigned char *data, unsigned int len);

    bool isConnected() const { return m_seq != nullptr; }
    void setMidiChannel(int channel) { m_midiChannel = channel; }
    int midiChannel() const { return m_midiChannel; }

    void setGlobalModes(bool globalSoak, bool globalEq) {
        m_globalPowerSoak = globalSoak;
        m_globalPowerEq = globalEq;
    }

    bool connectPorts(const QString &inPortId, const QString &outPortId);
    void disconnectPorts();

    bool isBusy() const { return m_isBackingUp || m_isRestoring; }

    void sendParameter(int paramId, int value255);
    void sendProgramChange(int program);
    void sendSystemConfig(bool globalSoak, bool globalEq, int mutesByte);
    bool sendPreset(int slotIndex, const PresetData &preset, const PresetData &referencePreset, int currentPresetFallback);
    void requestAmpState();

    void startFullBackup(bool askFilePath);
    void startFullRestore(const QVector<PresetData> &presets);

signals:
    void connectionStateChanged(bool connected);
    void ampSynced();
    void logMessage(const QString &htmlMessage);

    void programChangeReceived(int program);
    void parameterReceived(int paramId, int value255);
    void systemConfigReceived(bool globalSoak, bool globalEq, int mutesByte);
    void singlePresetDumpReceived(const QByteArray &raw47Bytes, bool isEditBuffer, int slotNumber);

    void fullBackupCompleted(const QVector<PresetData> &presets, bool askFilePath);
    void fullBackupFailed(const QString &reason, bool askFilePath);
    void restoreProgress(int current, int total);
    void fullRestoreCompleted();
    void fullRestoreFailed(const QString &reason);

private slots:
    void readMidi();
    void flushPendingParameter();

private:
    static constexpr int MAX_SYSEX_BUFFER_SIZE = 8192;
    static constexpr int MAX_RESTORE_RETRIES = 3;

    snd_seq_t *m_seq = nullptr;
    int m_localPort = -1;
    int m_inClient = -1;
    int m_inPort = -1;
    int m_outClient = -1;
    int m_outPort = -1;
    QTimer m_portWatchdogTimer;
    QTimer m_pollTimer;

    bool m_isAmpSynced = false;
    QTimer m_ampPollTimer;

    int m_midiChannel = 0;
    bool m_globalPowerSoak = false;
    bool m_globalPowerEq = false;

    QByteArray m_sysexRxBuffer;
    QTimer m_sysexRxTimeoutTimer;

    friend class TestGm40;

    // Helpers de test unitaire
    void processIncomingSysEx(const QByteArray &frame);
    void forceRestoreStartForTest(const QVector<PresetData> &presets);


    // Throttling (18 ms) et anti-écho par paramètre (250 ms)
    QTimer m_paramThrottleTimer;
    int m_pendingParamId = -1;
    int m_pendingParamVal = -1;
    QMap<int, qint64> m_lastParamTxMs;
    QElapsedTimer m_uptimeTimer;

    bool outputAlsaEvent(snd_seq_event_t &ev, const char *contextLabel);

    // État Backup (4108 octets)
    bool m_isBackingUp = false;
    bool m_backupAskFilePath = false;
    QTimer m_backupTimeoutTimer;

    // État Restore (ACK 0x4F avec max 3 tentatives)
    bool m_isRestoring = false;
    int m_restoreIndex = 0;
    int m_restoreRetries = 0;
    QVector<PresetData> m_restoreQueue;
    QTimer m_restoreTimeoutTimer;

    static bool parsePort(const QString &value, int &client, int &port);
    bool sendRawSysEx(const unsigned char *bytes, size_t size);
    void abortRestore(const QString &reason);
    static QString restoreDisconnectedReason(int slot1Based) {
        return QString("Restore aborted on Preset #%1 (MIDI disconnected).").arg(slot1Based);
    }
    QString formatSysExLog(int paramId, int value255) const;
};

#endif // GM40MIDICONTROLLER_H
