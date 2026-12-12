#include <QtTest>
#include <QTemporaryDir>
#include <QFile>

#include "presetdata.h"
#include "gm40storage.h"
#include "gm40midicontroller.h"

class TestGm40 : public QObject
{
    Q_OBJECT

private:
    // Helper de référence pour le calcul du checksum XOR Hughes & Kettner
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

        // Canaux (0, 42, 84, 126 -> 0..3)
        p.channelType = 0;   QCOMPARE(p.channelIndex(), 0);
        p.channelType = 42;  QCOMPARE(p.channelIndex(), 1);
        p.channelType = 84;  QCOMPARE(p.channelIndex(), 2);
        p.channelType = 126; QCOMPARE(p.channelIndex(), 3);
        QVERIFY(!p.isEmptyDefault());

        // Modulation (Type 0..3 + Rate 0..63, cas limite 255)
        p.setModulation(2, 45);
        QCOMPARE(p.modulationTypeIndex(), 2);
        QCOMPARE(p.modulationRate(), 45);

        p.setModulation(3, 63);
        QCOMPARE(p.modType, 255);
        QCOMPARE(p.modulationTypeIndex(), 3);
        QCOMPARE(p.modulationRate(), 63);

        // Power Soak (0, 32, 64, 96, 124 -> 0..4)
        p.powerSoak = 0;   QCOMPARE(p.powerSoakIndex(), 0);
        p.powerSoak = 32;  QCOMPARE(p.powerSoakIndex(), 1);
        p.powerSoak = 64;  QCOMPARE(p.powerSoakIndex(), 2);
        p.powerSoak = 96;  QCOMPARE(p.powerSoakIndex(), 3);
        p.powerSoak = 124; QCOMPARE(p.powerSoakIndex(), 4);

        // Conversion Delay ms <-> Graph (51 ms .. 1360 ms)
        QCOMPARE(graphToDelayMs(0), 51);
        QCOMPARE(graphToDelayMs(254), 1360);
        int graph = delayMsToGraph(500);
        int roundTripMs = graphToDelayMs(graph);
        QVERIFY(std::abs(roundTripMs - 500) <= 11); // Précision d'un pas MIDI (10.3 ms)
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
        loaded.number = 99; // Le numéro de slot ne doit pas être écrasé par un .gmp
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
};

QTEST_MAIN(TestGm40)
#include "test_gm40.moc"
