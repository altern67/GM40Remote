#include "shortcutsdialog.h"
#include "ui_shortcutsdialog.h"
#include <QPushButton>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTimer>
#include <QMessageBox>
#include <QPair>

ShortcutsDialog::ShortcutsDialog(const QMap<QString, QString> &currentShortcuts, QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ShortcutsDialog)
{
    ui->setupUi(this);

    auto initField = [this](QKeySequenceEdit *edit, const QString &seqStr) {
        m_fieldTexts[edit] = seqStr;
        edit->installEventFilter(this);
        if (auto *le = edit->findChild<QLineEdit*>()) {
            le->setReadOnly(true);
            le->installEventFilter(this);
            m_fieldTexts[le] = seqStr;
        }
        updateFieldDisplay(edit);
    };

    const QList<QPair<QString, QKeySequenceEdit*>> fields = {
        {"nextPreset",  ui->keyNextPreset},
        {"prevPreset",  ui->keyPrevPreset},
        {"presetList",  ui->keyPresetList},
        {"tap",         ui->keyTap},
        {"chClean",     ui->keyChClean},
        {"chCrunch",    ui->keyChCrunch},
        {"chLead",      ui->keyChLead},
        {"chUltra",     ui->keyChUltra},
        {"gainUp",      ui->keyGainUp},
        {"gainDown",    ui->keyGainDown},
        {"volUp",       ui->keyVolUp},
        {"volDown",     ui->keyVolDown},
        {"boost",       ui->keyBoost},
        {"mute",        ui->keyMute},
        {"reverb",      ui->keyReverb},
        {"delay",       ui->keyDelay},
        {"modulation",  ui->keyMod},
        {"noiseGate",   ui->keyNoiseGate},
        {"fxLoop",      ui->keyFxLoop},
        {"soakNext",    ui->keySoakNext},
        {"savePreset",  ui->keySavePreset},
        {"compare",     ui->keyCompare},
        {"restoreOrig", ui->keyRestoreOrig},
        {"libEditor",   ui->keyLibEditor}
    };

    for (const auto &pair : fields) {
        initField(pair.second, currentShortcuts.value(pair.first));
    }

    if (auto *resetBtn = ui->buttonBox->button(QDialogButtonBox::RestoreDefaults)) {
        connect(resetBtn, &QPushButton::clicked, this, &ShortcutsDialog::setDefaults);
    }
}

ShortcutsDialog::~ShortcutsDialog()
{
    delete ui;
}

void ShortcutsDialog::updateFieldDisplay(QWidget *widget)
{
    QString text = m_fieldTexts.value(widget);
    if (auto *le = widget->findChild<QLineEdit*>()) {
        le->setText(text);
    } else if (auto *leDirect = qobject_cast<QLineEdit*>(widget)) {
        leDirect->setText(text);
    }
}

bool ShortcutsDialog::eventFilter(QObject *obj, QEvent *event)
{
    if (!m_fieldTexts.contains(obj)) {
        return QDialog::eventFilter(obj, event);
    }

    QKeySequenceEdit *parentEdit = qobject_cast<QKeySequenceEdit*>(obj);
    if (!parentEdit) {
        parentEdit = qobject_cast<QKeySequenceEdit*>(obj->parent());
    }
    if (!parentEdit) return true;

    if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
        if (auto *le = parentEdit->findChild<QLineEdit*>()) {
            le->setPlaceholderText("None");
        }
        QTimer::singleShot(0, this, [this, parentEdit]() {
            updateFieldDisplay(parentEdit);
        });
        return false;
    }

    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent*>(event);
        int key = keyEvent->key();

        if ((key == Qt::Key_Backspace || key == Qt::Key_Delete) &&
            keyEvent->modifiers() == Qt::NoModifier) {
            m_fieldTexts[parentEdit].clear();
            if (auto *le = parentEdit->findChild<QLineEdit*>()) m_fieldTexts[le].clear();
            updateFieldDisplay(parentEdit);
            return true;
        }

        if (key == Qt::Key_Control || key == Qt::Key_Shift ||
            key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_AltGr) {
            return true;
        }

        QKeySequence newKey(QKeyCombination(keyEvent->modifiers(), static_cast<Qt::Key>(key)));
        QString keyStr = newKey.toString(QKeySequence::PortableText);

        // Vérification de doublons sur tous les champs QKeySequenceEdit du dialogue
        const QList<QKeySequenceEdit*> allEdits = findChildren<QKeySequenceEdit*>();
        for (QKeySequenceEdit *otherEdit : allEdits) {
            if (otherEdit == parentEdit) continue;

            QStringList otherList = m_fieldTexts[otherEdit].split(", ", Qt::SkipEmptyParts);
            if (otherList.contains(keyStr)) {
                QMessageBox::warning(this,
                                     "Duplicate Shortcut",
                                     QString("The key '%1' is already assigned to another action.\n"
                                             "Please remove it there first or choose another key.")
                                         .arg(keyStr));
                return true;
            }
        }

        QStringList list = m_fieldTexts[parentEdit].split(", ", Qt::SkipEmptyParts);
        if (!list.contains(keyStr)) {
            list.append(keyStr);
        }

        QString combined = list.join(", ");
        m_fieldTexts[parentEdit] = combined;
        if (auto *le = parentEdit->findChild<QLineEdit*>()) m_fieldTexts[le] = combined;
        updateFieldDisplay(parentEdit);

        return true;
    }
    return QDialog::eventFilter(obj, event);
}

void ShortcutsDialog::setDefaults()
{
    auto resetField = [this](QKeySequenceEdit *edit, const QString &def) {
        m_fieldTexts[edit] = def;
        if (auto *le = edit->findChild<QLineEdit*>()) m_fieldTexts[le] = def;
        updateFieldDisplay(edit);
    };

    resetField(ui->keyNextPreset,  "Num++");
    resetField(ui->keyPrevPreset,  "Num+-");
    resetField(ui->keyPresetList,  "L");
    resetField(ui->keyTap,         "T");
    resetField(ui->keyChClean,     "1");
    resetField(ui->keyChCrunch,    "2");
    resetField(ui->keyChLead,      "3");
    resetField(ui->keyChUltra,     "4");
    resetField(ui->keyGainUp,      "Right");
    resetField(ui->keyGainDown,    "Left");
    resetField(ui->keyVolUp,       "Up");
    resetField(ui->keyVolDown,     "Down");
    resetField(ui->keyBoost,       "Space");
    resetField(ui->keyMute,        "M");
    resetField(ui->keyReverb,      "R");
    resetField(ui->keyDelay,       "D");
    resetField(ui->keyMod,         "O");
    resetField(ui->keyNoiseGate,   "G");
    resetField(ui->keyFxLoop,      "F");
    resetField(ui->keySoakNext,    "P");
    resetField(ui->keySavePreset,  "Ctrl+S");
    resetField(ui->keyCompare,     "C");
    resetField(ui->keyRestoreOrig, "Ctrl+Z");
    resetField(ui->keyLibEditor,   "E");
}

QMap<QString, QString> ShortcutsDialog::shortcuts() const
{
    QMap<QString, QString> map;
    map["nextPreset"]  = m_fieldTexts.value(ui->keyNextPreset);
    map["prevPreset"]  = m_fieldTexts.value(ui->keyPrevPreset);
    map["presetList"]  = m_fieldTexts.value(ui->keyPresetList);
    map["tap"]         = m_fieldTexts.value(ui->keyTap);
    map["chClean"]     = m_fieldTexts.value(ui->keyChClean);
    map["chCrunch"]    = m_fieldTexts.value(ui->keyChCrunch);
    map["chLead"]      = m_fieldTexts.value(ui->keyChLead);
    map["chUltra"]     = m_fieldTexts.value(ui->keyChUltra);
    map["gainUp"]      = m_fieldTexts.value(ui->keyGainUp);
    map["gainDown"]    = m_fieldTexts.value(ui->keyGainDown);
    map["volUp"]       = m_fieldTexts.value(ui->keyVolUp);
    map["volDown"]     = m_fieldTexts.value(ui->keyVolDown);
    map["boost"]       = m_fieldTexts.value(ui->keyBoost);
    map["mute"]        = m_fieldTexts.value(ui->keyMute);
    map["reverb"]      = m_fieldTexts.value(ui->keyReverb);
    map["delay"]       = m_fieldTexts.value(ui->keyDelay);
    map["modulation"]  = m_fieldTexts.value(ui->keyMod);
    map["noiseGate"]   = m_fieldTexts.value(ui->keyNoiseGate);
    map["fxLoop"]      = m_fieldTexts.value(ui->keyFxLoop);
    map["soakNext"]    = m_fieldTexts.value(ui->keySoakNext);
    map["savePreset"]  = m_fieldTexts.value(ui->keySavePreset);
    map["compare"]     = m_fieldTexts.value(ui->keyCompare);
    map["restoreOrig"] = m_fieldTexts.value(ui->keyRestoreOrig);
    map["libEditor"]   = m_fieldTexts.value(ui->keyLibEditor);
    return map;
}
