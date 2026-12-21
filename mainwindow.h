#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QWheelEvent>
#include <QComboBox>
#include <QPushButton>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QTimer>
#include <QMenuBar>
#include <QMenu>
#include <QPainter>
#include <QMouseEvent>
#include <QLinearGradient>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QSizePolicy>
#include <QStringList>
#include <functional>
#include <algorithm>
#include <QElapsedTimer>
#include <QStyleOption>
#include <QButtonGroup>
#include <QQuickWidget>
#include <QQuickItem>
#include <QQmlContext>
#include <QFileDialog>
#include <QFile>
#include <QTextStream>
#include <QFileInfo>
#include <QVector>
#include <QShortcut>
#include <QSettings>
#include <QMap>
#include <QDir>
#include <QStyle>
#include <QScopedValueRollback>
#include <QCloseEvent>

#include "presetdata.h"
#include "gm40storage.h"
#include "gm40midicontroller.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

// --- Widgets Personnalisés promus de manière transparente dans Qt Designer ---
class RemoteKnob : public QQuickWidget
{
    Q_OBJECT
public:
    explicit RemoteKnob(QWidget *parent = nullptr) : QQuickWidget(parent) {
        setFixedSize(84, 84);
        setResizeMode(QQuickWidget::SizeRootObjectToView);
        setClearColor(Qt::transparent);

        rootContext()->setContextProperty("knobBridge", this);
        setSource(QUrl("qrc:/MetalKnob.qml"));
    }

    Q_INVOKABLE void notifyValueFromQml(int newValue) {
        if (!signalsBlocked() && onValueChanged) {
            onValueChanged(newValue);
        }
    }

    void setMaximum(int maxVal) {
        m_pendingMax = maxVal;
        if (!rootObject()) return;
        rootObject()->setProperty("maxValue", maxVal);
        if (value() > maxVal) {
            setValue(maxVal / 2);
        }
    }

    int maximum() const {
        return rootObject() ? rootObject()->property("maxValue").toInt() : m_pendingMax;
    }

    int value() const {
        return rootObject() ? rootObject()->property("value").toInt() : 128;
    }

    void setValue(int value) {
        if (!rootObject()) return;
        int clamped = std::clamp(value, 0, maximum());
        if (this->value() == clamped) return;

        rootObject()->setProperty("value", clamped);
        if (!signalsBlocked() && onValueChanged) {
            onValueChanged(clamped);
        }
    }

    std::function<void(int)> onValueChanged = nullptr;

private:
    int m_pendingMax = 255;
};

class AmpRotarySelector : public QQuickWidget
{
    Q_OBJECT
public:
    explicit AmpRotarySelector(QWidget *parent = nullptr) : QQuickWidget(parent) {
        setFixedSize(140, 160);
        setResizeMode(QQuickWidget::SizeRootObjectToView);
        setClearColor(Qt::transparent);
        setSource(QUrl("qrc:/AmpRotaryKnob.qml"));

        if (rootObject()) {
            connect(rootObject(), SIGNAL(selectorChanged(int)), this, SLOT(handleQmlChanged(int)));
        }
    }

    int value() const {
        return rootObject() ? rootObject()->property("value").toInt() : 0;
    }

    void setValue(int value) {
        if (!rootObject()) return;
        int clamped = std::clamp(value, 0, 3);
        rootObject()->setProperty("value", clamped);
        if (!signalsBlocked() && onSelectorChanged) {
            onSelectorChanged(clamped);
        }
    }

    void setOptions(const QStringList &opts, const QString &title) {
        if (!rootObject()) return;
        rootObject()->setProperty("options", QVariant::fromValue(opts));
        rootObject()->setProperty("title", title);
    }

    std::function<void(int)> onSelectorChanged = nullptr;

private slots:
    void handleQmlChanged(int index) {
        if (!signalsBlocked() && onSelectorChanged) {
            onSelectorChanged(index);
        }
    }
};

// --- Classe principale MainWindow ---
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    Ui::MainWindow *ui;
    Gm40MidiController *m_midi = nullptr;

    friend class TestGm40;

    QButtonGroup *m_powerSoakGroup = nullptr;
    int m_currentPreset = 0;
    int m_lastChannelIndex = 0;
    int m_midiChannel = 0;
    bool m_autoConnectMidi = true;
    bool m_initialSyncDone = false;
    bool m_isComparingOriginal = false;
    bool m_isApplyingPreset = false;
    QElapsedTimer tapTimer;
    bool m_promptSyncOnAmpResponse = false;

    // Gestion de la bibliothèque .gm40 (copie originale + copie de travail)
    QVector<PresetData> m_originalPresets;
    QVector<PresetData> m_workingPresets;
    QString m_currentLibraryPath;

    // Global settings
    bool m_globalPowerSoak = false;
    bool m_globalPowerEq = false;
    int m_channelCompPct = 50;
    bool m_hasChannelCompRef = false;
    bool m_refWasHighGain = false;
    int m_refGain = 128;
    int m_refVolume = 128;
    int m_lastMutesByte = 0;

    static void computeChannelCompensation(int compPct, bool wasHighGain, bool isHighGain,
                                           bool &hasRef, bool &refWasHighGain, int &refGain, int &refVolume,
                                           int &gain, int &volume);

    // Raccourcis clavier
    QMap<QString, QString> m_shortcuts;
    QMap<QString, QShortcut*> m_shortcutObjects;

    void setupKnobLabels();
    void setupMidiConnections();
    void createMenus();
    void openSettingsDialog();
    void openPresetSelectorDialog();
    void refreshPorts();
    void connectMidi();
    void disconnectMidi();
    bool m_ignoreMidiFeedback = false;

    void markPresetAsModified();
    bool promptSaveModifiedPreset(const QString &actionDescription);
    void switchToPreset(int targetPreset);
    void startFullBackup(bool askFilePath = true);
    void startFullRestore();

    void setupShortcuts();
    void applyShortcuts();
    void openShortcutsDialog();

    QString defaultLibraryDir() const { return Gm40Storage::defaultLibraryDir(); }
    QString settingsFilePath() const  { return Gm40Storage::settingsFilePath(); }

    void setLedActive(QLabel *led, bool active) {
        if (!led) return;
        led->setProperty("active", active);
        led->style()->unpolish(led);
        led->style()->polish(led);
        led->update();
    }

    // Gestion des presets .gm40
    void initDefaultPresets();
    void loadGm40File(const QString &filePath);
    void saveGm40File(const QString &filePath);
    PresetData captureCurrentUiState() const;
    void applyPresetToUi(const PresetData &p, bool sendToAmp);
    void updatePresetDisplay();

    // Helpers d'envoi délégués à m_midi
    void sendMidiSysExParam(int paramID, int value255);
    void sendMidiProgramChange(int program);
    void sendSystemConfig();
    void sendPresetToAmp(int slotIndex, const PresetData &p);
    void sendCurrentPresetToAmp();
    void syncMutedEffectsToAmp();

    PresetData& currentWorkingPreset() {
        if (m_workingPresets.size() < 128) m_workingPresets.resize(128);
        m_currentPreset = std::clamp(m_currentPreset, 0, static_cast<int>(m_workingPresets.size()) - 1);
        return m_workingPresets[m_currentPreset];
    }

    const PresetData& currentOriginalPreset() {
        if (m_originalPresets.size() < 128) m_originalPresets.resize(128);
        int idx = std::clamp(m_currentPreset, 0, static_cast<int>(m_originalPresets.size()) - 1);
        return m_originalPresets[idx];
    }

};

#endif // MAINWINDOW_H
