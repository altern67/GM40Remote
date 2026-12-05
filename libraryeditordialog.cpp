#include "libraryeditordialog.h"
#include "ui_libraryeditordialog.h"
#include "presetselectordialog.h"

#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QTextStream>
#include <QDir>
#include <QDropEvent>
#include <cmath>
#include <algorithm>
#include <QStyle>
#include <QTextBrowser>
#include <QDialogButtonBox>


typedef QVector<PresetData> PresetList;
typedef QList<int> IntList;
typedef QList<QListWidgetItem*> ItemList;

static QString getDefaultDir()
{
    QString fallbackDir = appDefaultFallbackDir();
    QSettings ptr(fallbackDir + "/.location", QSettings::IniFormat);
    QString dir = ptr.value("defaultDir", fallbackDir).toString();
    if (dir.isEmpty()) dir = fallbackDir;
    QDir().mkpath(dir);
    return dir;
}



LibraryEditorDialog::LibraryEditorDialog(const QVector<PresetData> &initialPresets,
                                         const QString &activeLibraryPath,
                                         QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::LibraryEditorDialog)
    , m_leftPresets(initialPresets)
    , m_leftPath(activeLibraryPath)
{
    ui->setupUi(this);
    ui->listLeft->viewport()->installEventFilter(this);
    ui->listRight->viewport()->installEventFilter(this);

    QString leftDisplay = m_leftPath.isEmpty() ? "Unsaved Library" : QFileInfo(m_leftPath).fileName();
    ui->lblLeftPath->setText(QString("File: %1").arg(leftDisplay));

    m_rightPresets.resize(128);
    for (int i = 0; i < 128; ++i) {
        m_rightPresets[i].number = i + 1;
        m_rightPresets[i].name = QString("Preset %1").arg(i + 1);
    }
    loadGm40FromFile(":/factory.gm40", m_rightPresets);
    m_rightPath = ":/factory.gm40";

    //
    markModified(true, false);
    markModified(false, false);

    refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
    refreshList(ui->listRight, m_rightPresets, ui->searchRight);
    if (ui->listLeft->count() > 0) ui->listLeft->setCurrentRow(0);
    if (ui->listRight->count() > 0) ui->listRight->setCurrentRow(0);

    auto bindFilter = [](QLineEdit *edit, QListWidget *list) {
        connect(edit, &QLineEdit::textChanged, list, [list](const QString &text) {
            for (int i = 0; i < list->count(); ++i)
                list->item(i)->setHidden(!list->item(i)->text().contains(text, Qt::CaseInsensitive));
        });
    };
    bindFilter(ui->searchLeft, ui->listLeft);
    bindFilter(ui->searchRight, ui->listRight);

    connect(ui->btnOpenLeft,        &QPushButton::clicked, this, [this]() { onOpenFile(true); });
    connect(ui->btnSaveLeft,        &QPushButton::clicked, this, [this]() { onSaveFile(true); });
    connect(ui->btnSaveAsLeft,      &QPushButton::clicked, this, [this]() { onSaveAsFile(true); });
    connect(ui->btnOpenRight,       &QPushButton::clicked, this, [this]() { onOpenFile(false); });
    connect(ui->btnSaveRight,       &QPushButton::clicked, this, [this]() { onSaveFile(false); });
    connect(ui->btnSaveAsRight,     &QPushButton::clicked, this, [this]() { onSaveAsFile(false); });
    connect(ui->btnCopyLeftToRight, &QPushButton::clicked, this, [this]() { onTransferPresets(true); });
    connect(ui->btnCopyRightToLeft, &QPushButton::clicked, this, [this]() { onTransferPresets(false); });

    connect(ui->btnCopyInternal, &QPushButton::clicked, this, &LibraryEditorDialog::onCopyInternal);
    connect(ui->btnSwapInternal, &QPushButton::clicked, this, &LibraryEditorDialog::onSwapInternal);
    connect(ui->btnMoveUp,       &QPushButton::clicked, this, &LibraryEditorDialog::onMoveUp);
    connect(ui->btnMoveDown,     &QPushButton::clicked, this, &LibraryEditorDialog::onMoveDown);
    connect(ui->btnRename,       &QPushButton::clicked, this, &LibraryEditorDialog::onRename);
    connect(ui->btnInitPreset,   &QPushButton::clicked, this, &LibraryEditorDialog::onInitPreset);
    connect(ui->btnExportPreset, &QPushButton::clicked, this, &LibraryEditorDialog::onExportPreset);
    connect(ui->btnImportPreset, &QPushButton::clicked, this, &LibraryEditorDialog::onImportPreset);

    connect(ui->listLeft,  &QListWidget::itemDoubleClicked, this, [this]() { setActiveSide(Side::Left); onRename(); });
    connect(ui->listRight, &QListWidget::itemDoubleClicked, this, [this]() { setActiveSide(Side::Right); onRename(); });

    connect(ui->btnAudition, &QPushButton::clicked, this, [this]() {
        PresetList &presets = this->activePresets();
        int row = this->activeListWidget()->currentRow();
        if (row >= 0 && row < presets.size()) emit auditionPresetRequested(presets[row]);
    });

    connect(ui->listLeft, &QListWidget::itemPressed, this, [this]() { setActiveSide(Side::Left); });
    connect(ui->listLeft, &QListWidget::currentRowChanged, this, [this](int row) {
        setActiveSide(Side::Left);
        if (row >= 0 && row < m_leftPresets.size()) {
            updateInspector(true, m_leftPresets[row]);
            if (ui->chkAutoAudition->isChecked()) emit auditionPresetRequested(m_leftPresets[row]);
        }
    });

    connect(ui->listRight, &QListWidget::itemPressed, this, [this]() { setActiveSide(Side::Right); });
    connect(ui->listRight, &QListWidget::currentRowChanged, this, [this](int row) {
        setActiveSide(Side::Right);
        if (row >= 0 && row < m_rightPresets.size()) {
            updateInspector(false, m_rightPresets[row]);
            if (ui->chkAutoAudition->isChecked()) emit auditionPresetRequested(m_rightPresets[row]);
        }
    });

    connect(ui->btnCreateNewLib, &QPushButton::clicked, this, &LibraryEditorDialog::onCreateNewLibrary);

    connect(ui->btnHelpLib, &QPushButton::clicked, this, [this]() {
        QDialog dlg(this);
        dlg.setWindowTitle("User Guide — Dual Library Editor");
        dlg.resize(780, 640);

        auto *layout = new QVBoxLayout(&dlg);
        auto *browser = new QTextBrowser(&dlg);
        browser->setOpenExternalLinks(true);

        QFile f(":/help.html");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            browser->setHtml(QString::fromUtf8(f.readAll()));
            browser->scrollToAnchor("library-editor");
        }
        layout->addWidget(browser);

        auto *btnBox = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
        connect(btnBox, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        layout->addWidget(btnBox);

        dlg.exec();
    });

    setActiveSide(Side::Left);
    if (!m_leftPresets.isEmpty())  updateInspector(true,  m_leftPresets.first());
    if (!m_rightPresets.isEmpty()) updateInspector(false, m_rightPresets.first());
}

LibraryEditorDialog::~LibraryEditorDialog() { delete ui; }


void LibraryEditorDialog::markModified(bool isLeft, bool dirty)
{
    if (isLeft) {
        m_leftDirty = dirty;
        QString name = m_leftPath.isEmpty() ? "Unsaved Library" : QFileInfo(m_leftPath).fileName();
        ui->lblLeftPath->setText(QString("File: %1%2").arg(dirty ? "*" : "").arg(name));
    } else {
        m_rightDirty = dirty;
        QString name = (m_rightPath == ":/factory.gm40") ? "Factory Bank" : QFileInfo(m_rightPath).fileName();
        ui->lblRightPath->setText(QString("File: %1%2").arg(dirty ? "*" : "").arg(name));
    }
}

void LibraryEditorDialog::done(int r)
{
    if (m_leftDirty || m_rightDirty) {
        QStringList unsaved;
        if (m_leftDirty)  unsaved << "• Library A (Left)";
        if (m_rightDirty) unsaved << "• Library B (Right)";

        QString msg = QString("Des modifications n'ont pas été enregistrées dans :\n%1\n\nVoulez-vous vraiment fermer sans enregistrer ?")
                          .arg(unsaved.join("\n"));

        if (QMessageBox::warning(this, "Modifications non enregistrées", msg,
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
    }
    QDialog::done(r);
}


void LibraryEditorDialog::updateInspector(bool isLeft, const PresetData &p)
{
    const QStringList channels   = {"Clean", "Crunch", "Lead", "Ultra"};
    const QStringList modTypes   = {"Chorus", "Flanger", "Phaser", "Tremolo"};
    const QStringList soakLevels = {"No Speaker", "1W", "5W", "20W", "40W"};

    int chIdx   = std::clamp((int)std::round(p.channelType / 42.0), 0, 3);
    int soakIdx = std::clamp((int)std::round(p.powerSoak / 31.0), 0, 4);
    int modType = std::clamp(p.modType / 64, 0, 3);
    int modRate = (p.modType == 255) ? 63 : (p.modType % 64);
    int delayMs = (int)std::round(51.0 + (p.delayTime * 5.13333));

    auto setBar = [](QProgressBar *b, QLabel *l, int v, const QString &txt = QString()) {
        int c = std::clamp(v, b->minimum(), b->maximum());
        b->setValue(c);
        l->setText(txt.isEmpty() ? QString::number(c) : txt);
    };

    QString header = QString("#%1 — %2").arg(p.number, 3, 10, QChar('0')).arg(p.name);
    QString badges = QString("Channel: %1   •   Soak: %2\nBoost: %3   •   Gate: %4   •   Loop: %5")
                         .arg(channels.at(chIdx), soakLevels.at(soakIdx),
                              p.channelBoost ? "ON" : "OFF", p.noiseGate ? "ON" : "OFF", p.fxLoop ? "ON" : "OFF");
    QString modStr = QString("MODULATION — %1").arg(modTypes.at(modType).toUpper());

    if (isLeft) {
        ui->lblLeftHeader->setText(header);
        ui->lblLeftBadges->setText(badges);
        ui->lblLeftModType->setText(modStr);
        setBar(ui->barLeftGain, ui->valLeftGain, p.gain);
        setBar(ui->barLeftVolume, ui->valLeftVolume, p.volume);
        setBar(ui->barLeftBass, ui->valLeftBass, p.bass);
        setBar(ui->barLeftMid, ui->valLeftMid, p.mid);
        setBar(ui->barLeftTreble, ui->valLeftTreble, p.treble);
        setBar(ui->barLeftResonance, ui->valLeftResonance, p.resonance);
        setBar(ui->barLeftPresence, ui->valLeftPresence, p.presence);
        setBar(ui->barLeftReverb, ui->valLeftReverb, p.reverb);
        setBar(ui->barLeftDelayLevel, ui->valLeftDelayLevel, p.delayLevel);
        setBar(ui->barLeftDelayTime, ui->valLeftDelayTime, p.delayTime, QString("%1 ms").arg(delayMs));
        setBar(ui->barLeftDelayFb, ui->valLeftDelayFb, p.delayFeedback);
        setBar(ui->barLeftModInt, ui->valLeftModInt, p.modIntensity);
        setBar(ui->barLeftModRate, ui->valLeftModRate, modRate);
    } else {
        ui->lblRightHeader->setText(header);
        ui->lblRightBadges->setText(badges);
        ui->lblRightModType->setText(modStr);
        setBar(ui->barRightGain, ui->valRightGain, p.gain);
        setBar(ui->barRightVolume, ui->valRightVolume, p.volume);
        setBar(ui->barRightBass, ui->valRightBass, p.bass);
        setBar(ui->barRightMid, ui->valRightMid, p.mid);
        setBar(ui->barRightTreble, ui->valRightTreble, p.treble);
        setBar(ui->barRightResonance, ui->valRightResonance, p.resonance);
        setBar(ui->barRightPresence, ui->valRightPresence, p.presence);
        setBar(ui->barRightReverb, ui->valRightReverb, p.reverb);
        setBar(ui->barRightDelayLevel, ui->valRightDelayLevel, p.delayLevel);
        setBar(ui->barRightDelayTime, ui->valRightDelayTime, p.delayTime, QString("%1 ms").arg(delayMs));
        setBar(ui->barRightDelayFb, ui->valRightDelayFb, p.delayFeedback);
        setBar(ui->barRightModInt, ui->valRightModInt, p.modIntensity);
        setBar(ui->barRightModRate, ui->valRightModRate, modRate);
    }
}

void LibraryEditorDialog::setActiveSide(Side side)
{
    m_activeSide = side;
    bool isLeft = (side == Side::Left);
    ui->lblActiveTarget->setText(isLeft ? "Target: Library A (Left)" : "Target: Library B (Right)");

    auto applyActive = [](QWidget *w, bool active) {
        w->setProperty("active", active);
        w->style()->unpolish(w);
        w->style()->polish(w);
    };

    applyActive(ui->leftGroup,      isLeft);
    applyActive(ui->inspLeftGroup,  isLeft);
    applyActive(ui->rightGroup,     !isLeft);
    applyActive(ui->inspRightGroup, !isLeft);
}



PresetList& LibraryEditorDialog::activePresets() { return (m_activeSide == Side::Left) ? m_leftPresets : m_rightPresets; }
QListWidget* LibraryEditorDialog::activeListWidget() const { return (m_activeSide == Side::Left) ? ui->listLeft : ui->listRight; }

bool LibraryEditorDialog::eventFilter(QObject *obj, QEvent *event)
{
    auto handleDrop = [&](QListWidget *dst, QListWidget *src, bool leftToRight) -> bool {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            if (((QDropEvent*)event)->source() == src) { ((QDropEvent*)event)->acceptProposedAction(); return true; }
        } else if (event->type() == QEvent::Drop) {
            QDropEvent *de = (QDropEvent*)event;
            if (de->source() == src) {
                QListWidgetItem *it = dst->itemAt(de->position().toPoint());
                dst->setCurrentRow(it ? dst->row(it) : std::max(0, dst->currentRow()));
                onTransferPresets(leftToRight);
                de->acceptProposedAction();
                return true;
            }
        }
        return false;
    };
    if (obj == ui->listLeft->viewport()  && handleDrop(ui->listLeft,  ui->listRight, false)) return true;
    if (obj == ui->listRight->viewport() && handleDrop(ui->listRight, ui->listLeft,  true))  return true;
    return QDialog::eventFilter(obj, event);
}
void LibraryEditorDialog::refreshList(QListWidget *listWidget, PresetList &presets, QLineEdit *searchBox)
{
    const QString slotsStr = "ABCD";
    const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};
    int prevRow = listWidget->currentRow();
    listWidget->blockSignals(true);
    listWidget->clear();
    for (int i = 0; i < presets.size(); ++i) {
        presets[i].number = i + 1;
        int chIdx = std::clamp((int)std::round(presets[i].channelType / 42.0), 0, 3);
        QString label = QString("%1  [%2-%3]  —  %4   (%5)")
                            .arg(i + 1, 3, 10, QChar('0')).arg((i / 4) + 1).arg(slotsStr.at(i % 4))
                            .arg(presets[i].name).arg(channels.at(chIdx));
        QListWidgetItem *item = new QListWidgetItem(label, listWidget);
        if (presets[i].name.compare("Empty Preset", Qt::CaseInsensitive) == 0) {
            item->setForeground(QColor("#888888"));
            QFont f = item->font(); f.setItalic(true); item->setFont(f);
        }
    }
    if (prevRow >= 0 && prevRow < listWidget->count()) listWidget->setCurrentRow(prevRow);
    listWidget->blockSignals(false);
    int cur = listWidget->currentRow();
    if (cur >= 0 && cur < presets.size()) updateInspector(listWidget == ui->listLeft, presets[cur]);
    if (searchBox && !searchBox->text().isEmpty()) emit searchBox->textChanged(searchBox->text());
}

void LibraryEditorDialog::onCreateNewLibrary()
{
    QString defaultDir = getDefaultDir();

    // 1. Boîte de choix du modèle de création
    QMessageBox box(this);
    box.setWindowTitle("Create New Library");
    box.setIcon(QMessageBox::Question);
    box.setText("How do you want to create the new library?");

    QPushButton *btnEmpty    = box.addButton("Create New Empty Library", QMessageBox::ActionRole);
    QPushButton *btnExisting = box.addButton("Copy Existing Library",    QMessageBox::ActionRole);
    QPushButton *btnFactory  = box.addButton("Copy Factory Library",     QMessageBox::ActionRole);
    QPushButton *btnCancel   = box.addButton(QMessageBox::Cancel);

    box.exec();
    QAbstractButton *clicked = box.clickedButton();
    if (!clicked || clicked == btnCancel) return;

    PresetList newPresets(128);

    // 2. Préparation des 128 presets selon l'option choisie
    if (clicked == btnEmpty) {
        for (int i = 0; i < 128; ++i) {
            PresetData def;
            def.number = i + 1;
            def.name = "Empty Preset";
            def.gain = 80;
            def.volume = 128;
            def.bass = 128;
            def.mid = 128;
            def.treble = 128;
            def.resonance = 128;
            def.presence = 128;
            def.channelType = 0;
            def.powerSoak = 32;
            newPresets[i] = def;
        }
    } else if (clicked == btnExisting) {
        QString srcFile = QFileDialog::getOpenFileName(this, "Select Existing Library to Copy",
                                                       defaultDir, "GM40 Files (*.gm40)");
        if (srcFile.isEmpty()) return;
        if (!loadGm40FromFile(srcFile, newPresets)) {
            QMessageBox::warning(this, "Error", "Unable to read the selected .gm40 file.");
            return;
        }
    } else if (clicked == btnFactory) {
        if (!loadGm40FromFile(":/factory.gm40", newPresets)) {
            QMessageBox::warning(this, "Error", "Unable to load factory presets.");
            return;
        }
    }

    // 3. Choix du nom et de l'emplacement du nouveau fichier dans le répertoire par défaut
    QString destFile = QFileDialog::getSaveFileName(this, "Save New Library As",
                                                    defaultDir + "/new_library.gm40",
                                                    "GM40 Files (*.gm40)");
    if (destFile.isEmpty()) return;
    if (!destFile.endsWith(".gm40", Qt::CaseInsensitive)) destFile += ".gm40";

    if (!saveGm40ToFile(destFile, newPresets)) {
        QMessageBox::warning(this, "Error", "Unable to write the new library file.");
        return;
    }

    // 4. Demande où ouvrir la nouvelle librairie
    QMessageBox openBox(this);
    openBox.setWindowTitle("Open New Library");
    openBox.setIcon(QMessageBox::Question);
    openBox.setText(QString("Library created:\n%1\n\nWhere do you want to open it?").arg(destFile));

    QPushButton *btnOpenA  = openBox.addButton("Open new library in Inspector A",      QMessageBox::ActionRole);
    QPushButton *btnOpenB  = openBox.addButton("Open new library in Inspector B",      QMessageBox::ActionRole);
    QPushButton *btnNoOpen = openBox.addButton("Do not open new library in Inspector", QMessageBox::RejectRole);

    openBox.exec();
    QAbstractButton *choice = openBox.clickedButton();
    if (!choice || choice == btnNoOpen) return;

    if (choice == btnOpenA) {
        if (m_leftDirty) {
            if (QMessageBox::question(this, "Modifications non enregistrées",
                                      "Library A contient des modifications non enregistrées. Continuer et écraser ?") != QMessageBox::Yes) {
                return;
            }
        }
        m_leftPresets = newPresets;
        m_leftPath = destFile;
        markModified(true, false);
        refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
        setActiveSide(Side::Left);
        emit librarySaved(m_leftPresets, m_leftPath);
    } else if (choice == btnOpenB) {
        if (m_rightDirty) {
            if (QMessageBox::question(this, "Modifications non enregistrées",
                                      "Library B contient des modifications non enregistrées. Continuer et écraser ?") != QMessageBox::Yes) {
                return;
            }
        }
        m_rightPresets = newPresets;
        m_rightPath = destFile;
        markModified(false, false);
        refreshList(ui->listRight, m_rightPresets, ui->searchRight);
        setActiveSide(Side::Right);
    }
}




void LibraryEditorDialog::onOpenFile(bool isLeft)
{
    if (isLeft ? m_leftDirty : m_rightDirty) {
        if (QMessageBox::question(this, "Modifications non enregistrées",
                                  "Cette librairie contient des modifications non enregistrées. Continuer et écraser ?") != QMessageBox::Yes)
            return;
    }

    QString file = QFileDialog::getOpenFileName(this,
                                                isLeft ? "Open Library A" : "Open Library B",
                                                getDefaultDir(),
                                                "GM40 Files (*.gm40)");
    if (file.isEmpty()) return;

    PresetList &target = isLeft ? m_leftPresets : m_rightPresets;
    if (loadGm40FromFile(file, target)) {
        (isLeft ? m_leftPath : m_rightPath) = file;
        markModified(isLeft, false);
        refreshList(isLeft ? ui->listLeft : ui->listRight, target, isLeft ? ui->searchLeft : ui->searchRight);
        setActiveSide(isLeft ? Side::Left : Side::Right);
    } else {
        QMessageBox::warning(this, "Error", "Unable to read the selected .gm40 file.");
    }
}




void LibraryEditorDialog::onSaveFile(bool isLeft)
{
    const QString &path = isLeft ? m_leftPath : m_rightPath;
    if (path.isEmpty() || path.startsWith(":/")) { onSaveAsFile(isLeft); return; }
    const PresetList &presets = isLeft ? m_leftPresets : m_rightPresets;
    if (saveGm40ToFile(path, presets)) {
        markModified(isLeft, false);
        if (isLeft) emit librarySaved(m_leftPresets, m_leftPath);
        QMessageBox::information(this, "Saved",
                                 isLeft ? QString("Library A saved and synchronized with the amp:\n%1").arg(path)
                                        : QString("Library B saved to:\n%1").arg(path));
    } else QMessageBox::warning(this, "Error", "Unable to write to file.");
}



void LibraryEditorDialog::onSaveAsFile(bool isLeft)
{
    QString defaultPath = getDefaultDir() + (isLeft ? "/library_A.gm40" : "/library_B.gm40");
    QString file = QFileDialog::getSaveFileName(this,
                                                "Save Library As",
                                                defaultPath,
                                                "GM40 Files (*.gm40)");
    if (file.isEmpty()) return;
    if (!file.endsWith(".gm40", Qt::CaseInsensitive)) file += ".gm40";

    const PresetList &presets = isLeft ? m_leftPresets : m_rightPresets;
    if (saveGm40ToFile(file, presets)) {
        (isLeft ? m_leftPath : m_rightPath) = file;
        markModified(isLeft, false);
        if (isLeft) emit librarySaved(m_leftPresets, m_leftPath);
        QMessageBox::information(this, "Saved",
                                 isLeft ? QString("Library A exported and synchronized with the amp:\n%1").arg(file)
                                        : QString("Library B exported to:\n%1").arg(file));
    } else {
        QMessageBox::warning(this, "Error", "Unable to write to file.");
    }
}



void LibraryEditorDialog::onTransferPresets(bool leftToRight)
{
    QListWidget *srcList = leftToRight ? ui->listLeft : ui->listRight;
    QListWidget *dstList = leftToRight ? ui->listRight : ui->listLeft;
    PresetList &srcPresets = leftToRight ? m_leftPresets : m_rightPresets;
    PresetList &dstPresets = leftToRight ? m_rightPresets : m_leftPresets;
    ItemList selected = srcList->selectedItems();
    int destStart = dstList->currentRow();
    if (selected.isEmpty() || destStart < 0 || destStart >= dstPresets.size()) return;
    IntList indices;
    for (QListWidgetItem *it : selected) indices.append(srcList->row(it));
    std::sort(indices.begin(), indices.end());
    if (indices.size() > 1) {
        int endSlot = std::min(128, destStart + (int)indices.size());
        if (QMessageBox::question(this, "Batch Copy",
                                  QString("Copy %1 presets into %2 (slots #%3 to #%4)?")
                                      .arg(indices.size()).arg(leftToRight ? "Library B" : "Library A").arg(destStart + 1).arg(endSlot)) != QMessageBox::Yes)
            return;
    }
    int target = destStart;
    for (int idx : indices) {
        if (target >= dstPresets.size()) break;
        dstPresets[target] = srcPresets[idx];
        dstPresets[target].number = target + 1;
        target++;
    }
    markModified(!leftToRight, true);
    refreshList(dstList, dstPresets, leftToRight ? ui->searchRight : ui->searchLeft);
    dstList->setCurrentRow(destStart);
    setActiveSide(leftToRight ? Side::Right : Side::Left);
}
void LibraryEditorDialog::onCopyInternal()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int src = list->currentRow();
    if (src < 0 || src >= presets.size()) return;
    QStringList names;
    for (const PresetData &p : presets) names.append(p.name);
    PresetSelectorDialog dlg(names, src, this);
    dlg.setWindowTitle(QString("Copy '%1' to which slot?").arg(presets[src].name));
    if (dlg.exec() == QDialog::Accepted) {
        int dst = dlg.selectedPresetIndex();
        if (dst >= 0 && dst < presets.size()) {
            presets[dst] = presets[src];
            presets[dst].number = dst + 1;
            markModified(m_activeSide == Side::Left, true);
            refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
            list->setCurrentRow(dst);
        }
    }
}
void LibraryEditorDialog::onSwapInternal()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int src = list->currentRow();
    if (src < 0 || src >= presets.size()) return;
    QStringList names;
    for (const PresetData &p : presets) names.append(p.name);
    PresetSelectorDialog dlg(names, src, this);
    dlg.setWindowTitle(QString("Swap '%1' with which slot?").arg(presets[src].name));
    if (dlg.exec() == QDialog::Accepted) {
        int dst = dlg.selectedPresetIndex();
        if (dst >= 0 && dst < presets.size() && dst != src) {
            std::swap(presets[src], presets[dst]);
            markModified(m_activeSide == Side::Left, true);
            refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
            list->setCurrentRow(dst);
        }
    }
}
void LibraryEditorDialog::onMoveUp()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int row = list->currentRow();
    if (row <= 0 || row >= presets.size()) return;
    std::swap(presets[row], presets[row - 1]);
    markModified(m_activeSide == Side::Left, true);
    refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
    list->setCurrentRow(row - 1);
}
void LibraryEditorDialog::onMoveDown()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int row = list->currentRow();
    if (row < 0 || row >= presets.size() - 1) return;
    std::swap(presets[row], presets[row + 1]);
    markModified(m_activeSide == Side::Left, true);
    refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
    list->setCurrentRow(row + 1);
}
void LibraryEditorDialog::onRename()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int row = list->currentRow();
    if (row < 0 || row >= presets.size()) return;
    bool ok = false;
    QString name = QInputDialog::getText(this, "Rename Preset", QString("New name for slot #%1:").arg(row + 1),
                                         QLineEdit::Normal, presets[row].name, &ok).trimmed();
    if (ok && !name.isEmpty()) {
        presets[row].name = name;
        markModified(m_activeSide == Side::Left, true);
        refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
        list->setCurrentRow(row);
    }
}
void LibraryEditorDialog::onInitPreset()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    ItemList selected = list->selectedItems();
    if (selected.isEmpty()) return;
    QString msg = (selected.size() == 1)
                      ? QString("Reset slot #%1 (%2) to a clean default template?").arg(list->row(selected.first()) + 1).arg(presets[list->row(selected.first())].name)
                      : QString("Reset %1 selected presets to a clean default template?").arg(selected.size());
    if (QMessageBox::question(this, "Reset Preset(s)", msg) != QMessageBox::Yes) return;
    for (QListWidgetItem *it : selected) {
        int r = list->row(it);
        if (r >= 0 && r < presets.size()) {
            PresetData def;
            def.number = r + 1; def.name = "Empty Preset";
            def.gain = 80; def.volume = 128; def.bass = 128; def.mid = 128; def.treble = 128;
            def.resonance = 128; def.presence = 128; def.channelType = 0; def.powerSoak = 32;
            presets[r] = def;
        }
    }
    markModified(m_activeSide == Side::Left, true);
    refreshList(list, presets, (m_activeSide == Side::Left) ? ui->searchLeft : ui->searchRight);
}
void LibraryEditorDialog::onExportPreset()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int row = list->currentRow();
    if (row < 0 || row >= presets.size()) return;

    const PresetData &p = presets[row];

    QString safeName = p.name;
    safeName.replace(QRegularExpression("[^a-zA-Z0-9_-]"), "_");
    if (safeName.isEmpty()) safeName = QString("Preset_%1").arg(row + 1);

    QString file = QFileDialog::getSaveFileName(this,
                                                "Export Single Preset",
                                                getDefaultDir() + "/" + safeName + ".gmp",
                                                "GM40 Single Preset (*.gmp)");
    if (file.isEmpty()) return;
    if (!file.endsWith(".gmp", Qt::CaseInsensitive)) file += ".gmp";

    QFile outFile(file);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Export Error", "Unable to write preset file to disk.");
        return;
    }

    QTextStream out(&outFile);
    out << "[preset]\n"
        << "name=" << p.name << "\n"
        << "modIntensity=" << p.modIntensity << "\n"
        << "powerSoak=" << p.powerSoak << "\n"
        << "delayTime=" << p.delayTime << "\n"
        << "channelType=" << p.channelType << "\n"
        << "noiseGate=" << p.noiseGate << "\n"
        << "channelBoost=" << p.channelBoost << "\n"
        << "bass=" << p.bass << "\n"
        << "mid=" << p.mid << "\n"
        << "treble=" << p.treble << "\n"
        << "modType=" << p.modType << "\n"
        << "resonance=" << p.resonance << "\n"
        << "presence=" << p.presence << "\n"
        << "delayFeedback=" << p.delayFeedback << "\n"
        << "volume=" << p.volume << "\n"
        << "delayLevel=" << p.delayLevel << "\n"
        << "gain=" << p.gain << "\n"
        << "reverb=" << p.reverb << "\n"
        << "fxLoop=" << p.fxLoop << "\n";

    QMessageBox::information(this, "Export Preset",
                             QString("Preset '%1' exported to:\n%2").arg(p.name, file));
}

void LibraryEditorDialog::onImportPreset()
{
    QListWidget *list = activeListWidget();
    PresetList &presets = activePresets();
    int row = list->currentRow();
    if (row < 0 || row >= presets.size()) return;

    QString file = QFileDialog::getOpenFileName(this,
                                                "Import Single Preset",
                                                getDefaultDir(),
                                                "GM40 Single Preset (*.gmp)");
    if (file.isEmpty()) return;

    QString targetLib = (m_activeSide == Side::Left) ? "Library A" : "Library B";
    if (QMessageBox::question(this,
                              "Import Preset",
                              QString("Overwrite %1 slot #%2 (%3) with '%4'?")
                                  .arg(targetLib)
                                  .arg(row + 1)
                                  .arg(presets[row].name)
                                  .arg(QFileInfo(file).fileName()),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QFile inFile(file);
    if (!inFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Import Error", "Unable to read the selected .gmp file.");
        return;
    }

    PresetData imported = presets[row];
    imported.number = row + 1;

    QTextStream in(&inFile);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line == "[preset]") continue;
        if (line.contains('=')) {
            int eq = line.indexOf('=');
            QString k = line.left(eq).trimmed();
            QString valStr = line.mid(eq + 1).trimmed();
            int v = valStr.toInt();

            if (k == "name")               imported.name = valStr;
            else if (k == "modIntensity")  imported.modIntensity = v;
            else if (k == "powerSoak")     imported.powerSoak = v;
            else if (k == "delayTime")     imported.delayTime = v;
            else if (k == "channelType")   imported.channelType = v;
            else if (k == "noiseGate")     imported.noiseGate = v;
            else if (k == "channelBoost")  imported.channelBoost = v;
            else if (k == "bass")          imported.bass = v;
            else if (k == "mid")           imported.mid = v;
            else if (k == "treble")        imported.treble = v;
            else if (k == "modType")       imported.modType = v;
            else if (k == "resonance")     imported.resonance = v;
            else if (k == "presence")      imported.presence = v;
            else if (k == "delayFeedback") imported.delayFeedback = v;
            else if (k == "volume")        imported.volume = v;
            else if (k == "delayLevel")    imported.delayLevel = v;
            else if (k == "gain")          imported.gain = v;
            else if (k == "reverb")        imported.reverb = v;
            else if (k == "fxLoop")        imported.fxLoop = v;
        }
    }

    presets[row] = imported;
    bool isLeft = (m_activeSide == Side::Left);
    markModified(isLeft, true);
    refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
    list->setCurrentRow(row);
    updateInspector(isLeft, presets[row]);

    if (ui->chkAutoAudition->isChecked()) {
        emit auditionPresetRequested(presets[row]);
    }
}

bool LibraryEditorDialog::loadGm40FromFile(const QString &filePath, PresetList &targetList)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    targetList.resize(128);
    QTextStream in(&file);
    PresetData cur;
    int idx = -1;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line == "[preset]") {
            if (idx >= 0 && idx < 128) targetList[idx] = cur;
            cur = PresetData();
        } else if (line.contains('=')) {
            int eq = line.indexOf('=');
            QString k = line.left(eq).trimmed();
            int v = line.mid(eq + 1).trimmed().toInt();
            if (k == "number")             { cur.number = v; idx = v - 1; }
            else if (k == "name")          cur.name = line.mid(eq + 1).trimmed();
            else if (k == "modIntensity")  cur.modIntensity = v;
            else if (k == "powerSoak")     cur.powerSoak = v;
            else if (k == "delayTime")     cur.delayTime = v;
            else if (k == "channelType")   cur.channelType = v;
            else if (k == "noiseGate")     cur.noiseGate = v;
            else if (k == "channelBoost")  cur.channelBoost = v;
            else if (k == "bass")          cur.bass = v;
            else if (k == "mid")           cur.mid = v;
            else if (k == "treble")        cur.treble = v;
            else if (k == "modType")       cur.modType = v;
            else if (k == "resonance")     cur.resonance = v;
            else if (k == "presence")      cur.presence = v;
            else if (k == "delayFeedback") cur.delayFeedback = v;
            else if (k == "volume")        cur.volume = v;
            else if (k == "delayLevel")    cur.delayLevel = v;
            else if (k == "gain")          cur.gain = v;
            else if (k == "reverb")        cur.reverb = v;
            else if (k == "fxLoop")        cur.fxLoop = v;
        }
    }
    if (idx >= 0 && idx < 128) targetList[idx] = cur;
    return true;
}
bool LibraryEditorDialog::saveGm40ToFile(const QString &filePath, const PresetList &sourceList)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream out(&file);
    for (int i = 0; i < 128; ++i) {
        const PresetData &p = sourceList[i];
        out << "[preset]\nnumber=" << (i + 1) << "\nname=" << p.name
            << "\nmodIntensity=" << p.modIntensity << "\npowerSoak=" << p.powerSoak
            << "\ndelayTime=" << p.delayTime << "\nchannelType=" << p.channelType
            << "\nnoiseGate=" << p.noiseGate << "\nchannelBoost=" << p.channelBoost
            << "\nbass=" << p.bass << "\nmid=" << p.mid << "\ntreble=" << p.treble
            << "\nmodType=" << p.modType << "\nresonance=" << p.resonance
            << "\npresence=" << p.presence << "\ndelayFeedback=" << p.delayFeedback
            << "\nvolume=" << p.volume << "\ndelayLevel=" << p.delayLevel
            << "\ngain=" << p.gain << "\nreverb=" << p.reverb << "\nfxLoop=" << p.fxLoop << "\n";
    }
    return true;
}