#include "gm40storage.h"
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QSettings>
#include <QDir>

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

    presets.resize(128);
    for (int i = 0; i < 128; ++i) {
        presets[i].number = i + 1;
        presets[i].name = QString("Preset %1").arg(i + 1);
    }

    QTextStream in(&file);
    PresetData current;
    int currentIdx = -1;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        if (line == "[preset]") {
            if (currentIdx >= 0 && currentIdx < 128) {
                presets[currentIdx] = current;
            }
            current = PresetData();
            currentIdx = -1;
        } else if (line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();
            current.applyKeyValue(key, val);
            if (key == "number") {
                currentIdx = current.number - 1;
            }
        }
    }
    if (currentIdx >= 0 && currentIdx < 128) {
        presets[currentIdx] = current;
    }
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

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line == "[preset]") continue;
        if (line.contains('=')) {
            int eqPos = line.indexOf('=');
            QString key = line.left(eqPos).trimmed();
            QString val = line.mid(eqPos + 1).trimmed();
            if (key != "number") {
                preset.applyKeyValue(key, val);
            }
        }
    }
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
