#include <QTest>
#include <QTemporaryDir>
#include <QFile>
#include <QSignalSpy>

#include "presetdata.h"
#include "gm40storage.h"
#include "gm40midicontroller.h"
#include "mainwindow.h"
#include "ui_mainwindow.h"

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
                } else if (cmd == 0x00 && ev->data.ext.len >= 15 && d[10] == 0x7F && d[11] == 0x7F) {
                    // Répond à la requête Edit Buffer (0x00) par une trame de 47 octets (0x40)
                    QByteArray editDump(47, 0x00);
                    editDump[0] = char(0xF0); editDump[1] = char(0x00); editDump[2] = char(0x20); editDump[3] = char(0x44);
                    editDump[5] = char(0x10); editDump[7] = char(0x0A); editDump[9] = char(0x40);
                    editDump[10] = char(0x7F); editDump[11] = char(0x7F);
                    editDump[45] = char(Gm40MidiController::computeChecksum(
                        reinterpret_cast<const unsigned char*>(editDump.constData()), 4, 44));
                    editDump[46] = char(0xF7);
                    sendSysEx(editDump);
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

        // Test de troncature à 64 caractères à l'écriture et relecture
        PresetData longNamePreset = original;
        longNamePreset.name = QString(80, 'A');
        QString longPath = tempDir.filePath("long_name.gmp");
        QVERIFY(Gm40Storage::saveSinglePreset(longPath, longNamePreset));
        PresetData reloadedLong;
        QVERIFY(Gm40Storage::loadSinglePreset(longPath, reloadedLong));
        QCOMPARE(reloadedLong.name.length(), 64);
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
        // 1. Trame Paramètre unique (15 octets) : Channel -> Ultra (param 31 = 0x1F, val 126 = 0x00 0x7E)
        // Log matériel vérifié : F0 00 20 44 00 10 00 09 00 04 1F 00 7E 68 F7
        QByteArray paramFrame = QByteArray::fromHex("F00020440010000900041F007E00F7");
        unsigned char csParam = computeHkChecksum(paramFrame, 4, 12);
        QCOMPARE(csParam, static_cast<unsigned char>(0x68));

        // 2. Trame Requête Config Système (0x10) : F0 00 20 44 00 10 00 09 00 10 1D F7
        QByteArray reqConfig = QByteArray::fromHex("F000204400100009001000F7");
        QCOMPARE(computeHkChecksum(reqConfig, 4, 9), static_cast<unsigned char>(0x1D));

        // 3. Trame Requête Edit Buffer (0x00) : F0 00 20 44 00 10 00 09 00 00 7F 7F 00 0D F7
        QByteArray reqEdit = QByteArray::fromHex("F00020440010000900007F7F0000F7");
        QCOMPARE(computeHkChecksum(reqEdit, 4, 12), static_cast<unsigned char>(0x0D));

        // 4. Trame Requête All Presets Dump (0x01) : F0 00 20 44 00 10 00 09 00 01 0C F7
        QByteArray reqAll = QByteArray::fromHex("F000204400100009000100F7");
        QCOMPARE(computeHkChecksum(reqAll, 4, 9), static_cast<unsigned char>(0x0C));

        // 5. Encodage 14-bit MSB/LSB (valeur 200 -> MSB = 1, LSB = 72)
        int val = 200;
        int msb = (val >> 7) & 0x7F;
        int lsb = val & 0x7F;
        QCOMPARE(msb, 1);
        QCOMPARE(lsb, 72);
        QCOMPARE((msb * 128) + lsb, 200);

        // 6. Vérification directe de Gm40MidiController::verifySysExChecksum (valide vs corrompu)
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

        // Témoin positif : fichier .gmp minimal valide avec une future clé inconnue -> doit être accepté
        QString validMinPath = tempDir.filePath("valid_min.gmp");
        QFile validFile(validMinPath);
        QVERIFY(validFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outValid(&validFile);
        outValid << "[preset]\nname=ValidMin\ngain=100\nvolume=100\nchannelType=0\nfutureParam=42\n";
        outValid.flush();
        validFile.close();

        PresetData validTarget;
        QVERIFY(Gm40Storage::loadSinglePreset(validMinPath, validTarget));
        QCOMPARE(validTarget.name, QString("ValidMin"));
        QCOMPARE(validTarget.gain, 100);

        // 1. Fichier .gm40 vide -> doit être rejeté
        QString emptyPath = tempDir.filePath("empty.gm40");
        QFile emptyFile(emptyPath);
        QVERIFY(emptyFile.open(QIODevice::WriteOnly));
        emptyFile.close();

        QVector<PresetData> bank;
        QVERIFY(!Gm40Storage::loadLibrary(emptyPath, bank));

        // 2. Fichier .gm40 tronqué (10 presets au lieu de 128) -> doit être rejeté
        QString truncPath = tempDir.filePath("truncated.gm40");
        QFile truncFile(truncPath);
        QVERIFY(truncFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&truncFile);
        for (int i = 0; i < 10; ++i) {
            PresetData p;
            p.number = i + 1;
            out << p.toIniBlock(true, i + 1);
        }
        out.flush();
        truncFile.close();
        QVERIFY(!Gm40Storage::loadLibrary(truncPath, bank));

        // 3. Fichier .gmp corrompu -> ne doit pas écraser le preset existant
        QString badGmpPath = tempDir.filePath("corrupt.gmp");
        QFile badGmp(badGmpPath);
        QVERIFY(badGmp.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outGmp(&badGmp);
        outGmp << "invalid garbage content\n";
        outGmp.flush();
        badGmp.close();

        PresetData target;
        target.name = "Original Intact";
        QVERIFY(!Gm40Storage::loadSinglePreset(badGmpPath, target));
        QCOMPARE(target.name, QString("Original Intact"));

        // 4. Fichier .gmp avec clé dupliquée -> doit être rejeté sans altérer target
        QString dupKeyPath = tempDir.filePath("dup_key.gmp");
        QFile dupFile(dupKeyPath);
        QVERIFY(dupFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outDup(&dupFile);
        outDup << "[preset]\nname=Test\ngain=100\ngain=120\nvolume=100\nchannelType=0\n";
        outDup.flush();
        dupFile.close();
        QVERIFY(!Gm40Storage::loadSinglePreset(dupKeyPath, target));
        QCOMPARE(target.name, QString("Original Intact"));

        // 5. Fichier .gmp sans champ obligatoire (volume manquant) -> doit être rejeté
        QString missingFieldPath = tempDir.filePath("missing_vol.gmp");
        QFile missFile(missingFieldPath);
        QVERIFY(missFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outMiss(&missFile);
        outMiss << "[preset]\nname=Test\ngain=100\nchannelType=0\n";
        outMiss.flush();
        missFile.close();
        QVERIFY(!Gm40Storage::loadSinglePreset(missingFieldPath, target));
        QCOMPARE(target.name, QString("Original Intact"));
        // 6. Préservation des clés futures (futureParam=42) après réécriture
        QString roundTripFuturePath = tempDir.filePath("future_roundtrip.gmp");
        QVERIFY(Gm40Storage::saveSinglePreset(roundTripFuturePath, validTarget));
        PresetData reloadedFuture;
        QVERIFY(Gm40Storage::loadSinglePreset(roundTripFuturePath, reloadedFuture));
        QCOMPARE(reloadedFuture.extraFields.value("futureParam"), QString("42"));

        // 7. Banque .gm40 avec clé dupliquée ou champ obligatoire manquant (channelType) -> rejetée
        QVector<PresetData> validBank(128);
        for (int i = 0; i < 128; ++i) validBank[i].number = i + 1;
        QString badBankPath = tempDir.filePath("bad_bank.gm40");
        QFile badBankFile(badBankPath);
        QVERIFY(badBankFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outBank(&badBankFile);
        outBank << "[preset]\nnumber=1\nname=NoChannel\ngain=100\nvolume=100\n";
        for (int i = 1; i < 128; ++i) outBank << validBank[i].toIniBlock(true, i + 1);
        outBank.flush();
        badBankFile.close();
        QVERIFY(!Gm40Storage::loadLibrary(badBankPath, bank));
        // 8. Banque .gm40 avec clé dupliquée -> rejetée
        QString dupBankPath = tempDir.filePath("dup_bank.gm40");
        QFile dupBankFile(dupBankPath);
        QVERIFY(dupBankFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outDupBank(&dupBankFile);
        outDupBank << "[preset]\nnumber=1\nname=DupKey\ngain=100\ngain=150\nvolume=100\nchannelType=0\n";
        for (int i = 1; i < 128; ++i) outDupBank << validBank[i].toIniBlock(true, i + 1);
        outDupBank.flush();
        dupBankFile.close();
        QVERIFY(!Gm40Storage::loadLibrary(dupBankPath, bank));

        // 9a. Valeur connue hors limites (gain=300) -> rejetée sans altérer target
        QString badGainPath = tempDir.filePath("bad_gain.gmp");
        QFile badGainFile(badGainPath);
        QVERIFY(badGainFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outBadGain(&badGainFile);
        outBadGain << "[preset]\nnumber=1\nname=BadGain\ngain=300\nvolume=100\nchannelType=0\n";
        outBadGain.flush();
        badGainFile.close();
        QVERIFY(!Gm40Storage::loadSinglePreset(badGainPath, target));
        QCOMPARE(target.name, QString("Original Intact"));

        // 9b. Numéro de slot hors limites (number=0) -> rejeté sans altérer target
        QString badNumPath = tempDir.filePath("bad_num.gmp");
        QFile badNumFile(badNumPath);
        QVERIFY(badNumFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream outBadNum(&badNumFile);
        outBadNum << "[preset]\nnumber=0\nname=BadNum\ngain=100\nvolume=100\nchannelType=0\n";
        outBadNum.flush();
        badNumFile.close();
        QVERIFY(!Gm40Storage::loadSinglePreset(badNumPath, target));
        QCOMPARE(target.name, QString("Original Intact"));

        // 10. Clé inconnue dans une banque .gm40 complète -> préservée après saveLibrary + loadLibrary
        validBank[0].extraFields.insert("futureBankFlag", "enabled");
        QString futureBankPath = tempDir.filePath("future_bank.gm40");
        QVERIFY(Gm40Storage::saveLibrary(futureBankPath, validBank));
        QVector<PresetData> reloadedFutureBank;
        QVERIFY(Gm40Storage::loadLibrary(futureBankPath, reloadedFutureBank));
        QCOMPARE(reloadedFutureBank[0].extraFields.value("futureBankFlag"), QString("enabled"));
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

        // 1. Simulation réception paramètre Volume -> 38 (trame réelle GM40)
        QByteArray volFrame = QByteArray::fromHex("F00020440010000A000439002615F7");
        midi.processIncomingSysEx(volFrame);
        QCOMPARE(spySync.count(), 1);
        QCOMPARE(spyParam.count(), 1);
        QCOMPARE(spyParam.at(0).at(0).toInt(), 57);
        QCOMPARE(spyParam.at(0).at(1).toInt(), 38);

        // 2. Simulation Restore complet 128 presets avec 128 ACK (0x7F)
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

        // 3. Simulation NAK répétés (4 NAK consécutifs -> arrêt propre après 3 retries)
        midi.forceRestoreStartForTest(bank);
        QByteArray nakFrame = QByteArray::fromHex("F00020440010000A004F00F7");
        for (int attempt = 0; attempt < 4; ++attempt) {
            midi.processIncomingSysEx(nakFrame);
        }
        QCOMPARE(spyRestoreFail.count(), 1);
        QVERIFY(spyRestoreFail.at(0).at(0).toString().contains("Preset #1"));

        // 4. Simulation Dump complet 4108 octets valide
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
        QVariant varBank = spyBackupDone.at(0).at(0);
        QVector<PresetData> receivedBank = varBank.value<QVector<PresetData>>();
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
        QSignalSpy spyEditDump(&controller, &Gm40MidiController::singlePresetDumpReceived);
        QSignalSpy spyBackup(&controller, &Gm40MidiController::fullBackupCompleted);
        QSignalSpy spyRestore(&controller, &Gm40MidiController::fullRestoreCompleted);

        // 1. Connexion réelle via ALSA Sequencer au port virtuel
        QVERIFY(controller.connectPorts(virtualAmp.portAddress, virtualAmp.portAddress));
        QCOMPARE(spyConnected.count(), 1);

        // 2. Test non-régression rallumage : réponse 0x50 seule -> déclenche requestAmpState() -> Edit Buffer 0x40
        QByteArray cfg = QByteArray::fromHex("F00020440010000A0050030000F7");
        cfg[12] = char(Gm40MidiController::computeChecksum(
            reinterpret_cast<const unsigned char*>(cfg.constData()), 4, 11));
        virtualAmp.sendSysEx(cfg);
        QVERIFY(spySynced.wait(1000));
        QVERIFY(spyEditDump.wait(1000));

        // 3. Backup complet 4108 octets via ALSA
        controller.startFullBackup(false);
        QVERIFY(spyBackup.wait(2000));
        QVariant varDumped = spyBackup.at(0).at(0);
        QVector<PresetData> dumped = varDumped.value<QVector<PresetData>>();
        QCOMPARE(dumped.size(), 128);
        QCOMPARE(dumped[0].gain, 170);

        // 4. Restore complet 128 presets avec 128 ACK via ALSA
        controller.startFullRestore(dumped);
        QVERIFY(spyRestore.wait(5000));
        QCOMPARE(virtualAmp.receivedPresetsCount, 128);

        // 5. Test d'abandon propre si déconnexion pendant une restauration
        bool connectedDuringFailureSignal = true;
        connect(&controller, &Gm40MidiController::fullRestoreFailed, &controller, [&]() {
            connectedDuringFailureSignal = controller.isConnected();
        });
        QSignalSpy spyRestoreAbort(&controller, &Gm40MidiController::fullRestoreFailed);
        controller.forceRestoreStartForTest(dumped);
        QVERIFY(controller.isBusy());
        controller.disconnectPorts();
        QVERIFY(!controller.isBusy());
        QCOMPARE(spyRestoreAbort.count(), 1);
        QVERIFY(!connectedDuringFailureSignal);
        QVERIFY(spyRestoreAbort.at(0).at(0).toString().contains("MIDI disconnected"));

        // 6. Test d'abandon propre si déconnexion pendant un backup (askFilePath == true)
        QVERIFY(controller.connectPorts(virtualAmp.portAddress, virtualAmp.portAddress));
        QSignalSpy spyBackupAbort(&controller, &Gm40MidiController::fullBackupFailed);
        controller.startFullBackup(true);
        QVERIFY(controller.isBusy());
        controller.disconnectPorts();
        QVERIFY(!controller.isBusy());
        QCOMPARE(spyBackupAbort.count(), 1);
        QCOMPARE(spyBackupAbort.at(0).at(1).toBool(), true);

        // 7. Test détection automatique de débranchement USB/MIDI à chaud (watchdog 1s)
        auto *hotPlugAmp = new VirtualGm40Amp();
        QVERIFY(!hotPlugAmp->portAddress.isEmpty());
        QVERIFY(controller.connectPorts(hotPlugAmp->portAddress, hotPlugAmp->portAddress));
        QVERIFY(controller.isConnected());

        spyConnected.clear();
        delete hotPlugAmp; // Simule le débranchement physique du câble USB
        QVERIFY(spyConnected.wait(2000));
        QCOMPARE(spyConnected.count(), 1);
        QCOMPARE(spyConnected.at(0).at(0).toBool(), false);
        QVERIFY(!controller.isConnected());
    }

    void testMainWindowUiStateRoundTrip()
    {
        MainWindow w;
        w.m_globalPowerSoak = false;
        w.m_globalPowerEq   = false;

        PresetData expected;
        expected.number        = 1;
        expected.name          = "Test UI RoundTrip";
        expected.channelType   = 84;   // Lead
        expected.channelBoost  = 127;
        expected.gain          = 185;
        expected.volume        = 142;
        expected.bass          = 110;
        expected.mid           = 165;
        expected.treble        = 190;
        expected.resonance     = 95;
        expected.presence      = 210;
        expected.reverb        = 75;
        expected.delayLevel    = 88;
        expected.delayTime     = 120;
        expected.delayFeedback = 64;
        expected.modIntensity  = 173;  // Garde-fou régression modIntensity
        expected.setModulation(2, 37); // Phaser, Rate 37
        expected.noiseGate     = 127;
        expected.fxLoop        = 127;
        expected.powerSoak     = 64;   // 5W
        expected.extraFields.insert("futureKey", "kept");

        w.m_workingPresets[0] = expected;
        w.m_currentPreset = 0;
        w.applyPresetToUi(expected, false);

        PresetData captured = w.captureCurrentUiState();

        QCOMPARE(captured.number, 1);
        QCOMPARE(captured.name, expected.name);
        QCOMPARE(captured.channelType, expected.channelType);
        QCOMPARE(captured.channelBoost, expected.channelBoost);
        QCOMPARE(captured.gain, expected.gain);
        QCOMPARE(captured.volume, expected.volume);
        QCOMPARE(captured.bass, expected.bass);
        QCOMPARE(captured.mid, expected.mid);
        QCOMPARE(captured.treble, expected.treble);
        QCOMPARE(captured.resonance, expected.resonance);
        QCOMPARE(captured.presence, expected.presence);
        QCOMPARE(captured.reverb, expected.reverb);
        QCOMPARE(captured.delayLevel, expected.delayLevel);
        QCOMPARE(captured.delayTime, expected.delayTime);
        QCOMPARE(captured.delayFeedback, expected.delayFeedback);
        QCOMPARE(captured.modIntensity, expected.modIntensity);
        QCOMPARE(captured.modType, expected.modType);
        QCOMPARE(captured.noiseGate, expected.noiseGate);
        QCOMPARE(captured.fxLoop, expected.fxLoop);
        QCOMPARE(captured.powerSoak, expected.powerSoak);
        QCOMPARE(captured.extraFields.value("futureKey"), QString("kept"));

        // Variante 2 : Modes globaux activés (powerSoak, resonance et presence doivent être préservés depuis existing)
        w.m_globalPowerSoak = true;
        w.m_globalPowerEq   = true;

        // Modifie directement les contrôles UI sans déclencher de side-effects (QSettings/MIDI)
        {
            QSignalBlocker bRes(w.ui->knobResonance);
            QSignalBlocker bPres(w.ui->knobPresence);
            w.ui->knobResonance->setValue(10);
            w.ui->knobPresence->setValue(20);
            if (auto *btnNoSp = w.m_powerSoakGroup->button(0)) {
                btnNoSp->setChecked(true);
            }
        }

        PresetData capturedGlobal = w.captureCurrentUiState();
        QCOMPARE(capturedGlobal.number, 1);
        QCOMPARE(capturedGlobal.powerSoak, 64);
        QCOMPARE(capturedGlobal.resonance, 95);
        QCOMPARE(capturedGlobal.presence, 210);
        QCOMPARE(capturedGlobal.modIntensity, 173);
        QCOMPARE(capturedGlobal.extraFields.value("futureKey"), QString("kept"));

        // Vérification de la protection contre l'écho MIDI exact sur Gain (56) et Volume (57)
        w.m_hasChannelCompRef = true;
        int currentUiGain = w.ui->knobGain->value();
        emit w.m_midi->parameterReceived(56, currentUiGain);
        QVERIFY(w.m_hasChannelCompRef); // Écho identique -> référence conservée

        // Rotation cran par cran sur l'ampli (v+1, v+2, v+3) -> chaque cran réinitialise la référence
        int baseGain = (currentUiGain <= 250) ? currentUiGain : (currentUiGain - 5);
        w.ui->knobGain->setValue(baseGain);
        for (int step = 1; step <= 3; ++step) {
            w.m_hasChannelCompRef = true;
            emit w.m_midi->parameterReceived(56, baseGain + step);
            QVERIFY(!w.m_hasChannelCompRef);
        }

        w.m_hasChannelCompRef = true;
        int currentUiVol = w.ui->knobVolume->value();
        emit w.m_midi->parameterReceived(57, currentUiVol);
        QVERIFY(w.m_hasChannelCompRef); // Écho identique -> référence conservée

        int baseVol = (currentUiVol <= 250) ? currentUiVol : (currentUiVol - 5);
        w.ui->knobVolume->setValue(baseVol);
        for (int step = 1; step <= 3; ++step) {
            w.m_hasChannelCompRef = true;
            emit w.m_midi->parameterReceived(57, baseVol + step);
            QVERIFY(!w.m_hasChannelCompRef);
        }
        // Vérification qu'un mute temporaire des interrupteurs d'effets n'écrase pas les niveaux enregistrés
        w.applyPresetToUi(expected, false);
        if (auto *btnMod = w.ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
            QSignalBlocker bMod(btnMod);
            btnMod->setChecked(false);
        }
        if (auto *btnDel = w.ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
            QSignalBlocker bDel(btnDel);
            btnDel->setChecked(false);
        }
        {
            QSignalBlocker bRev(w.ui->btnReverbSwitch);
            w.ui->btnReverbSwitch->setChecked(false);
        }

        PresetData capturedMuted = w.captureCurrentUiState();
        QCOMPARE(capturedMuted.modIntensity, expected.modIntensity);
        QCOMPARE(capturedMuted.delayLevel, expected.delayLevel);
        QCOMPARE(capturedMuted.reverb, expected.reverb);

        // Vérification de la mise à jour de m_lastMutesByte lors des bascules d'interrupteurs
        w.applyPresetToUi(expected, false); // Réarme tous les interrupteurs à ON
        w.m_lastMutesByte = 0;

        w.ui->btnMute->setChecked(true);
        QCOMPARE(w.m_lastMutesByte & 0x01, 0x01);

        w.ui->btnReverbSwitch->setChecked(false);
        QCOMPARE(w.m_lastMutesByte & 0x04, 0x04);
        w.ui->btnReverbSwitch->setChecked(true);
        QCOMPARE(w.m_lastMutesByte & 0x04, 0);

        if (auto *btnDel = w.ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
            btnDel->setChecked(false);
            QCOMPARE(w.m_lastMutesByte & 0x02, 0x02);
        }
        if (auto *btnMod = w.ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
            btnMod->setChecked(false);
            QCOMPARE(w.m_lastMutesByte & 0x08, 0x08);
        }
        // Vérification du couplage potard -> interrupteur (setValue(0) éteint, setValue(50) rallume)
        w.applyPresetToUi(expected, false);

        w.ui->knobRevLevel->setValue(0);
        QVERIFY(!w.ui->btnReverbSwitch->isChecked());
        QCOMPARE(w.m_lastMutesByte & 0x04, 0x04);
        w.ui->knobRevLevel->setValue(50);
        QVERIFY(w.ui->btnReverbSwitch->isChecked());
        QCOMPARE(w.m_lastMutesByte & 0x04, 0);

        if (auto *btnDel = w.ui->remotePanel->findChild<QToolButton*>("btnDelaySwitch")) {
            w.ui->knobDelLevel->setValue(0);
            QVERIFY(!btnDel->isChecked());
            QCOMPARE(w.m_lastMutesByte & 0x02, 0x02);
            w.ui->knobDelLevel->setValue(50);
            QVERIFY(btnDel->isChecked());
            QCOMPARE(w.m_lastMutesByte & 0x02, 0);
        }

        if (auto *btnMod = w.ui->remotePanel->findChild<QToolButton*>("btnModSwitch")) {
            w.ui->knobModIntensity->setValue(0);
            QVERIFY(!btnMod->isChecked());
            QCOMPARE(w.m_lastMutesByte & 0x08, 0x08);
            w.ui->knobModIntensity->setValue(50);
            QVERIFY(btnMod->isChecked());
            QCOMPARE(w.m_lastMutesByte & 0x08, 0);
        }
    }

    void testChannelCompensationRoundTrip()
    {
        // Scénario 1 : Départ en canal Clean (false) -> Lead (true) -> Ultra (true) -> Crunch (false)
        bool hasRef = false;
        bool refWasHigh = false;
        int refGain = 0;
        int refVol = 0;

        int gain = 180;
        int vol = 160;

        MainWindow::computeChannelCompensation(50, false, true, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QVERIFY(hasRef);
        QCOMPARE(gain, 90);
        QCOMPARE(vol, 80);

        MainWindow::computeChannelCompensation(50, true, true, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QCOMPARE(gain, 90);
        QCOMPARE(vol, 80);

        MainWindow::computeChannelCompensation(50, true, false, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QCOMPARE(gain, 180);
        QCOMPARE(vol, 160);

        // Scénario 2 : Départ en canal saturé (Lead, gain=200) -> Clean (clamp à 255) -> retour Lead (restitue 200)
        hasRef = false;
        gain = 200;
        vol = 100;

        MainWindow::computeChannelCompensation(50, true, false, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QVERIFY(hasRef);
        QCOMPARE(gain, 255); // 200 / 0.5 = 400 -> clampé à 255
        QCOMPARE(vol, 200);  // 100 / 0.5 = 200

        MainWindow::computeChannelCompensation(50, false, true, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QCOMPARE(gain, 200); // Restitution exacte malgré le clamp intermédiaire
        QCOMPARE(vol, 100);

        // Scénario 3 : compPct <= 0 (aucun changement) et compPct > 80 (clampé à 80 %, soit factor = 0.2)
        hasRef = false;
        gain = 150;
        vol = 100;

        MainWindow::computeChannelCompensation(0, false, true, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QVERIFY(!hasRef);
        QCOMPARE(gain, 150);
        QCOMPARE(vol, 100);

        MainWindow::computeChannelCompensation(95, false, true, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QVERIFY(hasRef);
        QCOMPARE(gain, 30); // 150 * 0.2 = 30
        QCOMPARE(vol, 20);  // 100 * 0.2 = 20

        // Scénario 4 : Réinitialisation manuelle (hasRef = false) établit une nouvelle référence
        gain = 120;
        vol = 80;
        hasRef = false;

        MainWindow::computeChannelCompensation(50, true, false, hasRef, refWasHigh, refGain, refVol, gain, vol);
        QVERIFY(hasRef);
        QCOMPARE(gain, 240);
        QCOMPARE(vol, 160);
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir isolatedHome;
    if (isolatedHome.isValid()) {
        qputenv("HOME", isolatedHome.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", (isolatedHome.path() + "/.config").toUtf8());
    }
    if (!qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    QApplication app(argc, argv);
    TestGm40 tc;
    return QTest::qExec(&tc, argc, argv);
}
#include "test_gm40.moc"
