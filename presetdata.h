#ifndef PRESETDATA_H
#define PRESETDATA_H

#include <QString>
#include <QVector>
#include <QMap>
#include <QDir>
#include <algorithm>
#include <cmath>

inline QString appDefaultFallbackDir()
{
    return QDir::homePath() + "/.config/GM40Remote";
}

struct PresetData {
    enum class KeyParseResult { Valid, Unknown, Invalid };

    int number = 1;
    QString name = "Empty preset";
    int modIntensity = 0;
    int powerSoak = 0;
    int delayTime = 0;
    int channelType = 0;
    int noiseGate = 0;
    int channelBoost = 0;
    int bass = 128;
    int mid = 128;
    int treble = 128;
    int modType = 0;
    int resonance = 128;
    int presence = 128;
    int delayFeedback = 0;
    int volume = 128;
    int delayLevel = 0;
    int gain = 128;
    int reverb = 0;
    int fxLoop = 0;

    // Clés inconnues éventuelles d'une version future conservées lors d'une réécriture
    QMap<QString, QString> extraFields;

    // --- Helpers de conversion normalisés ---
    int channelIndex() const {
        return std::clamp(static_cast<int>(std::round(channelType / 42.0)), 0, 3);
    }

    int modulationTypeIndex() const {
        return std::clamp(modType / 64, 0, 3);
    }

    int modulationRate() const {
        return (modType == 255) ? 63 : (modType % 64);
    }

    int powerSoakIndex() const {
        return std::clamp(static_cast<int>(std::round(powerSoak / 31.0)), 0, 4);
    }

    void setModulation(int typeIdx, int rate63) {
        int t = std::clamp(typeIdx, 0, 3);
        int r = std::clamp(rate63, 0, 63);
        modType = (t == 3 && r == 63) ? 255 : (t * 64 + r);
    }

    bool isEmptyDefault() const {
        return name.compare("Empty preset", Qt::CaseInsensitive) == 0
               && modIntensity == 0
               && powerSoak == 0
               && delayTime == 0
               && channelType == 0
               && noiseGate == 0
               && channelBoost == 0
               && bass == 128
               && mid == 128
               && treble == 128
               && modType == 0
               && resonance == 128
               && presence == 128
               && delayFeedback == 0
               && volume == 128
               && delayLevel == 0
               && gain == 128
               && reverb == 0
               && fxLoop == 0;
    }

    KeyParseResult applyKeyValue(const QString &key, const QString &val) {
        if (key == "name") {
            if (val.isEmpty()) return KeyParseResult::Invalid;
            name = val.left(64);
            return KeyParseResult::Valid;
        }
        bool ok = false;
        int v = val.toInt(&ok);

        if (key == "number") {
            if (!ok || v < 1 || v > 128) return KeyParseResult::Invalid;
            number = v;
            return KeyParseResult::Valid;
        }

        if (key == "modIntensity")       { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; modIntensity  = v; return KeyParseResult::Valid; }
        if (key == "powerSoak")          { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; powerSoak     = v; return KeyParseResult::Valid; }
        if (key == "delayTime")          { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; delayTime     = v; return KeyParseResult::Valid; }
        if (key == "channelType")        { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; channelType   = v; return KeyParseResult::Valid; }
        if (key == "noiseGate")          { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; noiseGate     = v; return KeyParseResult::Valid; }
        if (key == "channelBoost")       { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; channelBoost  = v; return KeyParseResult::Valid; }
        if (key == "bass")               { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; bass          = v; return KeyParseResult::Valid; }
        if (key == "mid")                { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; mid           = v; return KeyParseResult::Valid; }
        if (key == "treble")             { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; treble        = v; return KeyParseResult::Valid; }
        if (key == "modType")            { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; modType       = v; return KeyParseResult::Valid; }
        if (key == "resonance")          { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; resonance     = v; return KeyParseResult::Valid; }
        if (key == "presence")           { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; presence      = v; return KeyParseResult::Valid; }
        if (key == "delayFeedback")      { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; delayFeedback = v; return KeyParseResult::Valid; }
        if (key == "volume")             { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; volume        = v; return KeyParseResult::Valid; }
        if (key == "delayLevel")         { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; delayLevel    = v; return KeyParseResult::Valid; }
        if (key == "gain")               { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; gain          = v; return KeyParseResult::Valid; }
        if (key == "reverb")             { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; reverb        = v; return KeyParseResult::Valid; }
        if (key == "fxLoop")             { if (!ok || v < 0 || v > 255) return KeyParseResult::Invalid; fxLoop        = v; return KeyParseResult::Valid; }

        extraFields.insert(key, val);
        return KeyParseResult::Unknown;
    }

    QString toIniBlock(bool includeNumber, int slotNumber = 1) const {
        QString safeName = name.trimmed().isEmpty() ? QString("Empty preset") : name.trimmed().left(64);
        QString out;
        out += "[preset]\n";
        if (includeNumber) {
            out += QString("number=%1\n").arg(slotNumber);
        }
        out += QString("name=%1\n"
                       "modIntensity=%2\n"
                       "powerSoak=%3\n"
                       "delayTime=%4\n"
                       "channelType=%5\n"
                       "noiseGate=%6\n"
                       "channelBoost=%7\n"
                       "bass=%8\n"
                       "mid=%9\n"
                       "treble=%10\n"
                       "modType=%11\n"
                       "resonance=%12\n"
                       "presence=%13\n"
                       "delayFeedback=%14\n"
                       "volume=%15\n"
                       "delayLevel=%16\n"
                       "gain=%17\n"
                       "reverb=%18\n"
                       "fxLoop=%19\n")
                   .arg(safeName)
                   .arg(modIntensity)
                   .arg(powerSoak)
                   .arg(delayTime)
                   .arg(channelType)
                   .arg(noiseGate)
                   .arg(channelBoost)
                   .arg(bass)
                   .arg(mid)
                   .arg(treble)
                   .arg(modType)
                   .arg(resonance)
                   .arg(presence)
                   .arg(delayFeedback)
                   .arg(volume)
                   .arg(delayLevel)
                   .arg(gain)
                   .arg(reverb)
                   .arg(fxLoop);

        for (auto it = extraFields.cbegin(); it != extraFields.cend(); ++it) {
            out += QString("%1=%2\n").arg(it.key(), it.value());
        }
        return out;
    }
};

inline int graphToDelayMs(int v)
{
    int midiStep = std::clamp(v / 2, 0, 127);
    return static_cast<int>(std::round(51.0 + (midiStep * 1309.0) / 127.0));
}

inline int delayMsToGraph(int ms)
{
    int clampedMs = std::clamp(ms, 51, 1360);
    int midiStep = static_cast<int>(std::round(((clampedMs - 51) * 127.0) / 1309.0));
    return std::clamp(midiStep * 2, 0, 255);
}

#endif // PRESETDATA_H
