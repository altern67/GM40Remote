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
    for (int i = 0; i < 128; ++i) {
        tempPresets[i].number = i + 1;
        tempPresets[i].name = QString("Preset %1").arg(i + 1);
    }

    QTextStream in(&file);
    PresetData current;
    int currentIdx = -1;
    bool hasNumberField = false;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        if (line == "[preset]") {
            if (hasNumberField && currentIdx >= 0 && currentIdx < 128) {
                tempPresets[currentIdx] = current;
                slotLoaded[currentIdx] = true;
            }
            current = PresetData();
            currentIdx = -1;
            hasNumberField = false;
        } else if (line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();
            if (key == "number") {
                bool ok = false;
                int num = val.toInt(&ok);
                if (ok && num >= 1 && num <= 128) {
                    current.number = num;
                    currentIdx = num - 1;
                    hasNumberField = true;
                }
            } else {
                current.applyKeyValue(key, val);
            }
        }
    }

    if (hasNumberField && currentIdx >= 0 && currentIdx < 128) {
        tempPresets[currentIdx] = current;
        slotLoaded[currentIdx] = true;
    }

    // Vérifie que les 128 slots sont bien présents dans le fichier (rejette les fichiers vides ou tronqués)
    int validCount = 0;
    for (int i = 0; i < 128; ++i) {
        if (slotLoaded[i]) validCount++;
    }
    if (validCount != 128) {
        return false;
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

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line == "[preset]") continue;
        if (line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();
            if (key != "number") {
                temp.applyKeyValue(key, val);
                validKeys++;
            }
        }
    }

    // Rejette un fichier vide ou ne contenant aucune clé valide
    if (validKeys < 3) {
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
