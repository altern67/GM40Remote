#ifndef GM40STORAGE_H
#define GM40STORAGE_H

#include "presetdata.h"
#include <QString>
#include <QVector>

class Gm40Storage
{
public:
    static QString defaultLibraryDir();
    static QString settingsFilePath();

    static bool loadLibrary(const QString &filePath, QVector<PresetData> &presets);
    static bool saveLibrary(const QString &filePath, const QVector<PresetData> &presets);

    static bool loadSinglePreset(const QString &filePath, PresetData &preset);
    static bool saveSinglePreset(const QString &filePath, const PresetData &preset);
};

#endif // GM40STORAGE_H
