#include "gm40storage.h"
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QSettings>
#include <QDir>
#include <QVector>

QString Gm40Storage::defaultLibraryDir()
{
    QString fallbackDir = appDefaultFallbackDir();
    QSettings ptr(fallbackDir + "/.location", QSettings::IniFormat);
    QString dir = ptr.value("defaultDir", fallbackDir).toString();
    if (dir.isEmpty()) dir = fallbackDir;
    QDir().mkpath(dir);
    return dir;
}

QString Gm40Storage::settingsFilePath()
{
    return defaultLibraryDir() + "/GM40Remote.conf";
}

bool Gm40Storage::loadLibrary(const QString &filePath, QVector<PresetData> &presets)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    QVector<PresetData> tempPresets(128);
    QVector<bool> slotLoaded(128, false);

    QTextStream in(&file);
    PresetData current;
    int currentIdx = -1;
    bool inPresetBlock = false;
    bool hasNumberField = false;
    int validFieldCount = 0;

    auto commitCurrentBlock = [&]() -> bool {
        if (!inPresetBlock) return true;
        if (!hasNumberField || currentIdx < 0 || currentIdx >= 128) return false;
        if (slotLoaded[currentIdx]) return false; // Doublon détecté
        if (validFieldCount < 4) return false;    // Bloc incomplet (au moins number + name + gain/volume...)
        tempPresets[currentIdx] = current;
        slotLoaded[currentIdx] = true;
        return true;
    };

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) continue;

        if (line == "[preset]") {
            if (!commitCurrentBlock()) return false;
            current = PresetData();
            currentIdx = -1;
            inPresetBlock = true;
            hasNumberField = false;
            validFieldCount = 0;
        } else if (inPresetBlock && line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();

            if (!current.applyKeyValue(key, val)) {
                return false; // Clé inconnue ou valeur hors limites
            }
            validFieldCount++;
            if (key == "number") {
                if (hasNumberField) return false; // Double number= dans le même bloc
                currentIdx = current.number - 1;
                hasNumberField = true;
            }
        } else {
            return false; // Ligne malformée hors section [preset]
        }
    }

    if (!commitCurrentBlock()) return false;

    for (int i = 0; i < 128; ++i) {
        if (!slotLoaded[i]) return false;
    }

    presets = tempPresets;
    return true;
}

bool Gm40Storage::saveLibrary(const QString &filePath, const QVector<PresetData> &presets)
{
    if (presets.size() < 128) return false;

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;

    QTextStream out(&file);
    for (int i = 0; i < 128; ++i) {
        out << presets[i].toIniBlock(true, i + 1);
    }
    out.flush();
    if (out.status() != QTextStream::Ok) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

bool Gm40Storage::loadSinglePreset(const QString &filePath, PresetData &preset)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    PresetData temp = preset;
    int validKeys = 0;
    bool hasPresetHeader = false;
    bool hasName = false;
    bool hasGain = false;
    bool hasVolume = false;

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) continue;

        if (line == "[preset]") {
            if (hasPresetHeader) return false; // Un fichier .gmp ne doit contenir qu'un seul preset
            hasPresetHeader = true;
            continue;
        }

        if (!hasPresetHeader || !line.contains('=')) return false;

        int eqPos = line.indexOf('=');
        QString key = line.left(eqPos).trimmed();
        QString val = line.mid(eqPos + 1).trimmed();

        if (key == "number") continue;
        if (!temp.applyKeyValue(key, val)) return false; // Clé inconnue ou valeur hors limites

        validKeys++;
        if (key == "name")   hasName = true;
        if (key == "gain")   hasGain = true;
        if (key == "volume") hasVolume = true;
    }

    if (!hasPresetHeader || !hasName || !hasGain || !hasVolume || validKeys < 4) {
        return false;
    }

    preset = temp;
    return true;
}

bool Gm40Storage::saveSinglePreset(const QString &filePath, const PresetData &preset)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;

    QTextStream out(&file);
    out << preset.toIniBlock(false);
    out.flush();
    if (out.status() != QTextStream::Ok) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}
