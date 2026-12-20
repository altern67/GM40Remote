#include "gm40storage.h"
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QSettings>
#include <QDir>
#include <QVector>
#include <QSet>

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
    QSet<QString> seenKeys;

    auto commitCurrentBlock = [&]() -> bool {
        if (!inPresetBlock) return true;
        if (!seenKeys.contains("number") || currentIdx < 0 || currentIdx >= 128) return false;
        if (slotLoaded[currentIdx]) return false; // Doublon de slot interdit

        // Vérifie la présence explicite des champs obligatoires
        if (!seenKeys.contains("name") ||
            !seenKeys.contains("gain") ||
            !seenKeys.contains("volume") ||
            !seenKeys.contains("channelType")) {
            return false;
        }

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
            seenKeys.clear();
        } else if (inPresetBlock && line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();

            if (seenKeys.contains(key)) return false; // Clé dupliquée dans le même bloc interdite
            if (current.applyKeyValue(key, val) == PresetData::KeyParseResult::Invalid) {
                return false; // Valeur hors limites ou malformée
            }

            seenKeys.insert(key);
            if (key == "number") {
                currentIdx = current.number - 1;
            }
        } else {
            return false; // Ligne malformée hors section [preset]
        }
    }

    if (!commitCurrentBlock()) return false;

    for (int i = 0; i < 128; ++i) {
        if (!slotLoaded[i]) return false; // Les 128 slots doivent être présents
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
    temp.extraFields.clear();
    int preservedNumber = preset.number;
    bool hasPresetHeader = false;
    QSet<QString> seenKeys;

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) continue;

        if (line == "[preset]") {
            if (hasPresetHeader) return false; // Un seul bloc [preset] autorisé par fichier .gmp
            hasPresetHeader = true;
            continue;
        }

        if (!hasPresetHeader || !line.contains('=')) return false;

        int eqPos = line.indexOf('=');
        QString key = line.left(eqPos).trimmed();
        QString val = line.mid(eqPos + 1).trimmed();

        if (seenKeys.contains(key)) return false; // Clé dupliquée interdite
        if (temp.applyKeyValue(key, val) == PresetData::KeyParseResult::Invalid) {
            return false; // Valeur hors limites ou malformée (y compris number=1..128)
        }

        seenKeys.insert(key);
    }

    if (!hasPresetHeader ||
        !seenKeys.contains("name") ||
        !seenKeys.contains("gain") ||
        !seenKeys.contains("volume") ||
        !seenKeys.contains("channelType")) {
        return false;
    }

    temp.number = preservedNumber;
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
