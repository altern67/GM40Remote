#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QSignalSpy>

#include "presetdata.h"
#include "gm40storage.h"
#include "gm40midicontroller.h"

class VirtualGm40Amp : public QObject
{
    Q_OBJECT
public:
    snd_seq_t *seq = nullptr;
    int portId = -1;
    QString portAddress;
    QTimer pollTimer;
    int receivedPresetsCount = 0;

    explicit VirtualGm40Amp(QObject *parent = nullptr) : QObject(parent)
    {
        if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) >= 0) {
            snd_seq_set_client_name(seq, "Virtual GM40 Amp");
            portId = snd_seq_create_simple_port(seq, "Amp MIDI",
                                                SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE |
                                                    SND_SEQ_PORT_CAP_READ  | SND_SEQ_PORT_CAP_SUBS_READ,
                                                SND_SEQ_PORT_TYPE_APPLICATION);
            if (portId >= 0) {
                portAddress = QString("%1:%2").arg(snd_seq_client_id(seq)).arg(portId);
                connect(&pollTimer, &QTimer::timeout, this, &VirtualGm40Amp::processAlsaEvents);
                pollTimer.start(5);
            }
        }
    }

    ~VirtualGm40Amp() override
    {
        pollTimer.stop();
        if (seq) snd_seq_close(seq);
    }

    void sendSysEx(const QByteArray &frame)
    {
        if (!seq || portId < 0) return;
        snd_seq_event_t ev;
        snd_seq_ev_clear(&ev);
        snd_seq_ev_set_source(&ev, portId);
        snd_seq_ev_set_subs(&ev);
        snd_seq_ev_set_direct(&ev);
        snd_seq_ev_set_sysex(&ev, static_cast<size_t>(frame.size()),
                             const_cast<char*>(frame.constData()));
        snd_seq_event_output(seq, &ev);
        snd_seq_drain_output(seq);
    }

private slots:
    void processAlsaEvents()
    {
        if (!seq) return;
        snd_seq_event_t *ev = nullptr;
        while (snd_seq_event_input(seq, &ev) >= 0) {
            if (!ev) break;
            if (ev->type == SND_SEQ_EVENT_SYSEX && ev->data.ext.len >= 12) {
                const auto *d = static_cast<const unsigned char*>(ev->data.ext.ptr);
                unsigned char cmd = d[9];

                if (cmd == 0x10) {
                    // Répond avec Config Système (0x50)
                    QByteArray cfg = QByteArray::fromHex("F00020440010000A0050030000F7");
                    cfg[12] = char(Gm40MidiController::computeChecksum(
                        reinterpret_cast<const unsigned char*>(cfg.constData()), 4, 11));
                    sendSysEx(cfg);
                } else if (cmd == 0x01) {
                    // Répond avec Dump complet 128 presets (0x41, 4108 octets)
                    QByteArray dump(4108, 0x00);
                    dump[0] = char(0xF0); dump[1] = char(0x00); dump[2] = char(0x20); dump[3] = char(0x44);
                    dump[5] = char(0x10); dump[7] = char(0x0A); dump[9] = char(0x41);
                    dump[10] = char(1); dump[11] = char(42); // Preset #1 Gain = 170
                    dump[4106] = char(Gm40MidiController::computeChecksum(
                        reinterpret_cast<const unsigned char*>(dump.constData()), 4, 4105));
                    dump[4107] = char(0xF7);
                    sendSysEx(dump);
                } else if (cmd == 0x40 && ev->data.ext.len == 47 && d[10] == 0x00) {
                    // Écriture d'un preset en mémoire flash -> répond ACK (0x4F 0x7F)
                    receivedPresetsCount++;
                    QByteArray ack = QByteArray::fromHex("F00020440010000A004F7FF7");
                    sendSysEx(ack);
                }
            }
            snd_seq_free_event(ev);
        }
    }
};

class TestGm40 : public QObject
{
    Q_OBJECT

private:
    static unsigned char computeHkChecksum(const QByteArray &frame, int startIdx, int endIdx)
    {
        unsigned char xorSum = 0x14;
        for (int i = startIdx; i <= endIdx; ++i) {
            xorSum ^= static_cast<unsigned char>(frame.at(i));
        }
        return xorSum & 0x7F;
    }

private slots:
    void testPresetDataConversions()
    {
        PresetData p;
        QVERIFY(p.isEmptyDefault());

        p.channelType = 0;   QCOMPARE(p.channelIndex(), 0);
        p.channelType = 42;  QCOMPARE(p.channelIndex(), 1);
        p.channelType = 84;  QCOMPARE(p.channelIndex(), 2);
        p.channelType = 126; QCOMPARE(p.channelIndex(), 3);
        QVERIFY(!p.isEmptyDefault());

        p.setModulation(2, 45);
        QCOMPARE(p.modulationTypeIndex(), 2);
        QCOMPARE(p.modulationRate(), 45);

        p.setModulation(3, 63);
        QCOMPARE(p.modType, 255);
        QCOMPARE(p.modulationTypeIndex(), 3);
        QCOMPARE(p.modulationRate(), 63);

        p.powerSoak = 0;   QCOMPARE(p.powerSoakIndex(), 0);
        p.powerSoak = 32;  QCOMPARE(p.powerSoakIndex(), 1);
        p.powerSoak = 64;  QCOMPARE(p.powerSoakIndex(), 2);
        p.powerSoak = 96;  QCOMPARE(p.powerSoakIndex(), 3);
        p.powerSoak = 124; QCOMPARE(p.powerSoakIndex(), 4);

        QCOMPARE(graphToDelayMs(0), 51);
        QCOMPARE(graphToDelayMs(254), 1360);
        int graph = delayMsToGraph(500);
        int roundTripMs = graphToDelayMs(graph);
        QVERIFY(std::abs(roundTripMs - 500) <= 11);
    }

    void testSinglePresetStorageGmp()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        PresetData original;
        original.number        = 42;
        original.name          = "Lead Solo 80s";
        original.channelType   = 84;
        original.channelBoost  = 127;
        original.gain          = 195;
        original.volume        = 160;
        original.bass          = 140;
        original.mid           = 175;
        original.treble        = 150;
        original.resonance     = 110;
        original.presence      = 135;
        original.reverb        = 68;
        original.delayLevel    = 92;
        original.delayTime     = 112;
        original.delayFeedback = 80;
        original.modIntensity  = 55;
        original.setModulation(1, 24);
        original.noiseGate     = 127;
        original.fxLoop        = 127;
        original.powerSoak     = 64;

        QString gmpPath = tempDir.filePath("test_solo.gmp");
        QVERIFY(Gm40Storage::saveSinglePreset(gmpPath, original));

        PresetData loaded;
        loaded.number = 99;
        QVERIFY(Gm40Storage::loadSinglePreset(gmpPath, loaded));

        QCOMPARE(loaded.number, 99);
        QCOMPARE(loaded.name, original.name);
        QCOMPARE(loaded.channelType, original.channelType);
        QCOMPARE(loaded.channelBoost, original.channelBoost);
        QCOMPARE(loaded.gain, original.gain);
        QCOMPARE(loaded.volume, original.volume);
        QCOMPARE(loaded.bass, original.bass);
        QCOMPARE(loaded.mid, original.mid);
        QCOMPARE(loaded.treble, original.treble);
        QCOMPARE(loaded.resonance, original.resonance);
        QCOMPARE(loaded.presence, original.presence);
        QCOMPARE(loaded.reverb, original.reverb);
        QCOMPARE(loaded.delayLevel, original.delayLevel);
        QCOMPARE(loaded.delayTime, original.delayTime);
        QCOMPARE(loaded.delayFeedback, original.delayFeedback);
        QCOMPARE(loaded.modIntensity, original.modIntensity);
        QCOMPARE(loaded.modType, original.modType);
        QCOMPARE(loaded.noiseGate, original.noiseGate);
        QCOMPARE(loaded.fxLoop, original.fxLoop);
        QCOMPARE(loaded.powerSoak, original.powerSoak);
    }

    void testFullLibraryStorageGm40()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        QVector<PresetData> bank(128);
        for (int i = 0; i < 128; ++i) {
            bank[i].number = i + 1;
            bank[i].name   = QString("Bank Patch %1").arg(i + 1);
            bank[i].gain   = (i * 2) % 256;
            bank[i].volume = 255 - ((i * 2) % 256);
        }

        QString gm40Path = tempDir.filePath("full_bank.gm40");
        QVERIFY(Gm40Storage::saveLibrary(gm40Path, bank));

        QVector<PresetData> reloaded;
        QVERIFY(Gm40Storage::loadLibrary(gm40Path, reloaded));
        QCOMPARE(reloaded.size(), 128);

        for (int i = 0; i < 128; ++i) {
            QCOMPARE(reloaded[i].number, i + 1);
            QCOMPARE(reloaded[i].name, bank[i].name);
            QCOMPARE(reloaded[i].gain, bank[i].gain);
            QCOMPARE(reloaded[i].volume, bank[i].volume);
        }
    }

    void testSysExChecksumsAndEncoding()
    {
        QByteArray paramFrame = QByteArray::fromHex("F00020440010000900041F007E00F7");
        unsigned char csParam = computeHkChecksum(paramFrame, 4, 12);
        QCOMPARE(csParam, static_cast<unsigned char>(0x68));

        QByteArray reqConfig = QByteArray::fromHex("F000204400100009001000F7");
        QCOMPARE(computeHkChecksum(reqConfig, 4, 9), static_cast<unsigned char>(0x1D));

        QByteArray reqEdit = QByteArray::fromHex("F00020440010000900007F7F0000F7");
        QCOMPARE(computeHkChecksum(reqEdit, 4, 12), static_cast<unsigned char>(0x0D));

        QByteArray reqAll = QByteArray::fromHex("F000204400100009000100F7");
        QCOMPARE(computeHkChecksum(reqAll, 4, 9), static_cast<unsigned char>(0x0C));

        int val = 200;
        int msb = (val >> 7) & 0x7F;
        int lsb = val & 0x7F;
        QCOMPARE(msb, 1);
        QCOMPARE(lsb, 72);
        QCOMPARE((msb * 128) + lsb, 200);

        QByteArray validLog = QByteArray::fromHex("F00020440010000A000439002615F7");
        QVERIFY(Gm40MidiController::verifySysExChecksum(
            reinterpret_cast<const unsigned char*>(validLog.constData()), validLog.size()));

        QByteArray corruptedLog = QByteArray::fromHex("F00020440010000A00043900267FF7");
        QVERIFY(!Gm40MidiController::verifySysExChecksum(
            reinterpret_cast<const unsigned char*>(corruptedLog.constData()), corruptedLog.size()));
    }

    void testCorruptedAndTruncatedFiles()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        QString emptyPath = tempDir.filePath("empty.gm40");
        QFile emptyFile(emptyPath);
        QVERIFY(emptyFile.open(QIODevice::WriteOnly));
        emptyFile.close();

        QVector<PresetData> bank;
        QVERIFY(!Gm40Storage::loadLibrary(emptyPath, bank));

        QString truncPath = tempDir.filePath("truncated.gm40");
        QFile truncFile(truncPath);
        QVERIFY(truncFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&truncFile);
        for (int i = 0; i < 10; ++i) {
            PresetData p;
            p.number = i + 1;
            out << p.toIniBlock(true, i + 1);
        }
        truncFile.close();
        QVERIFY(!Gm40Storage::loadLibrary(truncPath, bank));

        QString badGmpPath = tempDir.filePath("corrupt.gmp");
        QFile badGmp(badGmpPath);
        QVERIFY(badGmp.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outGmp(&badGmp);
        outGmp << "invalid garbage content\n";
        badGmp.close();

        PresetData target;
        target.name = "Original Intact";
        QVERIFY(!Gm40Storage::loadSinglePreset(badGmpPath, target));
        QCOMPARE(target.name, QString("Original Intact"));
    }

    void testMalformedSysExFrames()
    {
        QByteArray tooShort = QByteArray::fromHex("F00020440010F7");
        QVERIFY(!Gm40MidiController::verifySysExChecksum(
            reinterpret_cast<const unsigned char*>(tooShort.constData()), tooShort.size()));

        QByteArray validAck = QByteArray::fromHex("F00020440010000A004F7FF7");
        QVERIFY(Gm40MidiController::verifySysExChecksum(
            reinterpret_cast<const unsigned char*>(validAck.constData()), validAck.size()));
    }

    void testSimulatedMidiAckNakAndDump()
    {
        Gm40MidiController midi;
        QSignalSpy spySync(&midi, &Gm40MidiController::ampSynced);
        QSignalSpy spyParam(&midi, &Gm40MidiController::parameterReceived);
        QSignalSpy spyProgress(&midi, &Gm40MidiController::restoreProgress);
        QSignalSpy spyRestoreDone(&midi, &Gm40MidiController::fullRestoreCompleted);
        QSignalSpy spyRestoreFail(&midi, &Gm40MidiController::fullRestoreFailed);
        QSignalSpy spyBackupDone(&midi, &Gm40MidiController::fullBackupCompleted);

        QByteArray volFrame = QByteArray::fromHex("F00020440010000A000439002615F7");
        midi.processIncomingSysEx(volFrame);
        QCOMPARE(spySync.count(), 1);
        QCOMPARE(spyParam.count(), 1);
        QCOMPARE(spyParam.at(0).at(0).toInt(), 57);
        QCOMPARE(spyParam.at(0).at(1).toInt(), 38);

        QVector<PresetData> bank(128);
        midi.forceRestoreStartForTest(bank);
        QCOMPARE(spyProgress.count(), 1);
        QCOMPARE(spyProgress.at(0).at(0).toInt(), 1);

        QByteArray ackFrame = QByteArray::fromHex("F00020440010000A004F7FF7");
        for (int i = 0; i < 128; ++i) {
            midi.processIncomingSysEx(ackFrame);
        }
        QCOMPARE(spyProgress.count(), 128);
        QCOMPARE(spyProgress.last().at(0).toInt(), 128);
        QCOMPARE(spyProgress.last().at(1).toInt(), 128);
        QCOMPARE(spyRestoreDone.count(), 1);

        midi.forceRestoreStartForTest(bank);
        QByteArray nakFrame = QByteArray::fromHex("F00020440010000A004F00F7");
        for (int attempt = 0; attempt < 4; ++attempt) {
            midi.processIncomingSysEx(nakFrame);
        }
        QCOMPARE(spyRestoreFail.count(), 1);
        QVERIFY(spyRestoreFail.at(0).at(0).toString().contains("Preset #1"));

        QByteArray fullDump(4108, 0x00);
        fullDump[0] = char(0xF0);
        fullDump[1] = char(0x00);
        fullDump[2] = char(0x20);
        fullDump[3] = char(0x44);
        fullDump[5] = char(0x10);
        fullDump[7] = char(0x0A);
        fullDump[9] = char(0x41);
        fullDump[10] = char(1);
        fullDump[11] = char(72);
        fullDump[4106] = char(Gm40MidiController::computeChecksum(
            reinterpret_cast<const unsigned char*>(fullDump.constData()), 4, 4105));
        fullDump[4107] = char(0xF7);

        midi.processIncomingSysEx(fullDump);
        QCOMPARE(spyBackupDone.count(), 1);
        QVector<PresetData> receivedBank = spyBackupDone.at(0).at(0).value<QVector<PresetData>>();
        QCOMPARE(receivedBank.size(), 128);
        QCOMPARE(receivedBank[0].gain, 200);
    }

    void testRealAlsaVirtualAmpLoopback()
    {
        VirtualGm40Amp virtualAmp;
        if (virtualAmp.portAddress.isEmpty()) {
            QSKIP("ALSA sequencer not available in this environment");
        }

        Gm40MidiController controller;
        QSignalSpy spyConnected(&controller, &Gm40MidiController::connectionStateChanged);
        QSignalSpy spySynced(&controller, &Gm40MidiController::ampSynced);
        QSignalSpy spyBackup(&controller, &Gm40MidiController::fullBackupCompleted);
        QSignalSpy spyRestore(&controller, &Gm40MidiController::fullRestoreCompleted);

        QVERIFY(controller.connectPorts(virtualAmp.portAddress, virtualAmp.portAddress));
        QCOMPARE(spyConnected.count(), 1);

        controller.requestAmpState();
        QVERIFY(spySynced.wait(1000));

        controller.startFullBackup(false);
        QVERIFY(spyBackup.wait(2000));
        QVector<PresetData> dumped = spyBackup.at(0).at(0).value<QVector<PresetData>>();
        QCOMPARE(dumped.size(), 128);
        QCOMPARE(dumped[0].gain, 170);

        controller.startFullRestore(dumped);
        QVERIFY(spyRestore.wait(5000));
        QCOMPARE(virtualAmp.receivedPresetsCount, 128);

        controller.disconnectPorts();
    }
};

QTEST_MAIN(TestGm40)
#include "test_gm40.moc"
