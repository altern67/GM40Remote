#include "libraryeditordialog.h"
#include "ui_libraryeditordialog.h"
#include "presetselectordialog.h"
#include "gm40storage.h"

#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QListWidgetItem>
#include <QInputDialog>
#include <QRegularExpression>
#include <QTextBrowser>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QDropEvent>
#include <QKeyEvent>
#include <QBrush>
#include <QFont>
#include <QStyle>
#include <algorithm>

LibraryEditorDialog::LibraryEditorDialog(const QVector<PresetData> &initialPresets,
                                         const QString &activeLibraryPath,
                                         QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::LibraryEditorDialog)
    , m_leftPresets(initialPresets)
    , m_leftPath(activeLibraryPath)
{
    ui->setupUi(this);
    m_leftPresets.resize(128);
    m_rightPresets.resize(128);

    // Configuration du Glisser-Déposer (Drag & Drop)
    ui->listLeft->setAcceptDrops(true);
    ui->listLeft->setDropIndicatorShown(true);
    ui->listLeft->setDragDropMode(QAbstractItemView::DragDrop);
    ui->listLeft->setDefaultDropAction(Qt::CopyAction);

    ui->listRight->setAcceptDrops(true);
    ui->listRight->setDropIndicatorShown(true);
    ui->listRight->setDragDropMode(QAbstractItemView::DragDrop);
    ui->listRight->setDefaultDropAction(Qt::CopyAction);


    ui->listLeft->installEventFilter(this);
    ui->listRight->installEventFilter(this);
    ui->listLeft->viewport()->installEventFilter(this);
    ui->listRight->viewport()->installEventFilter(this);
    if (m_leftPath.isEmpty()) {
        ui->lblLeftPath->setText("File: Active Buffer");
    } else {
        ui->lblLeftPath->setText(QString("File: %1").arg(QFileInfo(m_leftPath).fileName()));
        ui->lblLeftPath->setToolTip(m_leftPath);
    }

    QString diskFactory = Gm40Storage::defaultLibraryDir() + "/factory.gm40";
    if (QFile::exists(diskFactory) && Gm40Storage::loadLibrary(diskFactory, m_rightPresets)) {
        m_rightPath = diskFactory;
        ui->lblRightPath->setText("File: factory.gm40");
        ui->lblRightPath->setToolTip(diskFactory);
    } else if (Gm40Storage::loadLibrary(":/factory.gm40", m_rightPresets)) {
        m_rightPath = ":/factory.gm40";
        ui->lblRightPath->setText("File: Factory Bank");
    } else {
        for (int i = 0; i < 128; ++i) {
            m_rightPresets[i].number = i + 1;
            m_rightPresets[i].name = QString("Preset %1").arg(i + 1);
        }
    }

    refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
    refreshList(ui->listRight, m_rightPresets, ui->searchRight);
    setActiveSide(Side::Left);

    connect(ui->searchLeft, &QLineEdit::textChanged, this, [this]() {
        refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
    });
    connect(ui->searchRight, &QLineEdit::textChanged, this, [this]() {
        refreshList(ui->listRight, m_rightPresets, ui->searchRight);
    });
    connect(ui->listLeft, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_leftPresets.size()) {
            setActiveSide(Side::Left);
            updateInspector(true, m_leftPresets[row]);
            if (ui->chkAutoAudition->isChecked()) emit auditionPresetRequested(m_leftPresets[row]);
        }
    });
    connect(ui->listRight, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_rightPresets.size()) {
            setActiveSide(Side::Right);
            updateInspector(false, m_rightPresets[row]);
            if (ui->chkAutoAudition->isChecked()) emit auditionPresetRequested(m_rightPresets[row]);
        }
    });

    connect(ui->btnOpenLeft,    &QPushButton::clicked, this, [this]() { onOpenFile(true); });
    connect(ui->btnSaveLeft,    &QPushButton::clicked, this, [this]() { onSaveFile(true); });
    connect(ui->btnSaveAsLeft,  &QPushButton::clicked, this, [this]() { onSaveAsFile(true); });
    connect(ui->btnOpenRight,   &QPushButton::clicked, this, [this]() { onOpenFile(false); });
    connect(ui->btnSaveRight,   &QPushButton::clicked, this, [this]() { onSaveFile(false); });
    connect(ui->btnSaveAsRight, &QPushButton::clicked, this, [this]() { onSaveAsFile(false); });

    connect(ui->btnCopyLeftToRight, &QPushButton::clicked, this, [this]() { onTransferPresets(true); });
    connect(ui->btnCopyRightToLeft, &QPushButton::clicked, this, [this]() { onTransferPresets(false); });
    connect(ui->btnCopyInternal,    &QPushButton::clicked, this, &LibraryEditorDialog::onCopyInternal);
    connect(ui->btnSwapInternal,    &QPushButton::clicked, this, &LibraryEditorDialog::onSwapInternal);
    connect(ui->btnMoveUp,          &QPushButton::clicked, this, &LibraryEditorDialog::onMoveUp);
    connect(ui->btnMoveDown,        &QPushButton::clicked, this, &LibraryEditorDialog::onMoveDown);
    connect(ui->btnRename,          &QPushButton::clicked, this, &LibraryEditorDialog::onRename);
    connect(ui->btnInitPreset,      &QPushButton::clicked, this, &LibraryEditorDialog::onInitPreset);
    connect(ui->btnExportPreset,    &QPushButton::clicked, this, &LibraryEditorDialog::onExportPreset);
    connect(ui->btnImportPreset,    &QPushButton::clicked, this, &LibraryEditorDialog::onImportPreset);
    connect(ui->btnAudition, &QPushButton::clicked, this, [this]() {
        int row = activeListWidget()->currentRow();
        auto &vec = activePresets();
        if (row >= 0 && row < vec.size()) emit auditionPresetRequested(vec[row]);
    });

    connect(ui->btnCreateNewLib, &QPushButton::clicked, this, &LibraryEditorDialog::onCreateNewLibrary);
    connect(ui->btnHelpLib, &QPushButton::clicked, this, [this]() {
        QDialog dlg(this);
        dlg.setWindowTitle("User Guide — Dual Library Editor");
        dlg.resize(740, 560);
        auto *layout = new QVBoxLayout(&dlg);
        auto *browser = new QTextBrowser(&dlg);
        browser->setOpenExternalLinks(true);
        QFile f(":/help.html");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            browser->setHtml(QString::fromUtf8(f.readAll()));
        }
        layout->addWidget(browser);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
        connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        layout->addWidget(box);
        dlg.exec();
    });

    connect(ui->listLeft,  &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { setActiveSide(Side::Left); onRename(); });
    connect(ui->listRight, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { setActiveSide(Side::Right); onRename(); });

    if (ui->listLeft->count() > 0)  ui->listLeft->setCurrentRow(0);
    if (ui->listRight->count() > 0) ui->listRight->setCurrentRow(0);
    setActiveSide(Side::Left);
}

LibraryEditorDialog::~LibraryEditorDialog()
{
    delete ui;
}

void LibraryEditorDialog::done(int r)
{
    if (m_leftDirty || m_rightDirty) {
        QMessageBox msg(this);
        msg.setWindowTitle("Unsaved Changes");
        msg.setIcon(QMessageBox::Warning);
        msg.setText("You have unsaved changes in the Library Editor.\nWhat would you like to do?");

        QPushButton *btnSave    = msg.addButton("Save", QMessageBox::AcceptRole);
        QPushButton *btnDiscard = msg.addButton("Discard Changes", QMessageBox::DestructiveRole);
        QPushButton *btnCancel  = msg.addButton("Cancel", QMessageBox::RejectRole);
        msg.setDefaultButton(btnSave);

        msg.exec();

        if (msg.clickedButton() == btnCancel || !msg.clickedButton()) {
            return; // Annule la fermeture et reste dans l'éditeur
        }

        if (msg.clickedButton() == btnSave) {
            if (m_leftDirty)  onSaveFile(true);
            if (m_rightDirty) onSaveFile(false);
            if (m_leftDirty || m_rightDirty) return; // Si l'utilisateur a annulé le "Save As..."
        }
    }
    QDialog::done(r);
}


void LibraryEditorDialog::markModified(bool isLeft, bool dirty)
{
    if (isLeft) {
        m_leftDirty = dirty;
        QString base = m_leftPath.isEmpty() ? "Active Buffer" : QFileInfo(m_leftPath).fileName();
        ui->lblLeftPath->setText(QString("File: %1%2").arg(base, dirty ? " *" : ""));
    } else {
        m_rightDirty = dirty;
        QString base = m_rightPath.startsWith(":/") ? "Factory Bank" : QFileInfo(m_rightPath).fileName();
        ui->lblRightPath->setText(QString("File: %1%2").arg(base, dirty ? " *" : ""));
    }
}

void LibraryEditorDialog::setActiveSide(Side side)
{
    m_activeSide = side;
    bool isLeft = (side == Side::Left);

    auto refreshStyle = [](QWidget *w, bool active) {
        w->setProperty("active", active);
        w->style()->unpolish(w);
        w->style()->polish(w);
        w->update();
    };

    refreshStyle(ui->leftGroup, isLeft);
    refreshStyle(ui->inspLeftGroup, isLeft);
    refreshStyle(ui->rightGroup, !isLeft);
    refreshStyle(ui->inspRightGroup, !isLeft);

    ui->lblActiveTarget->setText(isLeft ? "Target: Library A (Left)" : "Target: Library B (Right)");
}

QVector<PresetData>& LibraryEditorDialog::activePresets()
{
    return (m_activeSide == Side::Left) ? m_leftPresets : m_rightPresets;
}

QListWidget* LibraryEditorDialog::activeListWidget() const
{
    return (m_activeSide == Side::Left) ? ui->listLeft : ui->listRight;
}

void LibraryEditorDialog::updateInspector(bool isLeft, const PresetData &p)
{
    const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};
    const QStringList modTypes = {"CHORUS", "FLANGER", "PHASER", "TREMOLO"};
    const QStringList soaks    = {"No Speaker", "1W", "5W", "20W", "40W"};

    int chIdx   = p.channelIndex();
    int soakIdx = p.powerSoakIndex();
    int mType   = p.modulationTypeIndex();
    int mRate   = p.modulationRate();
    int delMs   = graphToDelayMs(p.delayTime);

    QString headerText = QString("#%1 — %2").arg(p.number, 3, 10, QChar('0')).arg(p.name);
    QString badgesText = QString("Channel: %1%2 • Soak: %3\nNoise Gate: %4 • FX Loop: %5")
                             .arg(channels.at(chIdx))
                             .arg(p.channelBoost != 0 ? " (+Boost)" : "")
                             .arg(soaks.at(soakIdx))
                             .arg(p.noiseGate != 0 ? "ON" : "OFF")
                             .arg(p.fxLoop != 0 ? "ON" : "OFF");

    if (isLeft) {
        ui->lblLeftHeader->setText(headerText);
        ui->lblLeftBadges->setText(badgesText);
        ui->barLeftGain->setValue(p.gain);             ui->valLeftGain->setText(QString::number(p.gain));
        ui->barLeftVolume->setValue(p.volume);         ui->valLeftVolume->setText(QString::number(p.volume));
        ui->barLeftBass->setValue(p.bass);             ui->valLeftBass->setText(QString::number(p.bass));
        ui->barLeftMid->setValue(p.mid);               ui->valLeftMid->setText(QString::number(p.mid));
        ui->barLeftTreble->setValue(p.treble);         ui->valLeftTreble->setText(QString::number(p.treble));
        ui->barLeftResonance->setValue(p.resonance);   ui->valLeftResonance->setText(QString::number(p.resonance));
        ui->barLeftPresence->setValue(p.presence);     ui->valLeftPresence->setText(QString::number(p.presence));
        ui->barLeftReverb->setValue(p.reverb);         ui->valLeftReverb->setText(QString::number(p.reverb));
        ui->barLeftDelayLevel->setValue(p.delayLevel); ui->valLeftDelayLevel->setText(QString::number(p.delayLevel));
        ui->barLeftDelayTime->setValue(p.delayTime);   ui->valLeftDelayTime->setText(QString("%1 ms").arg(delMs));
        ui->barLeftDelayFb->setValue(p.delayFeedback); ui->valLeftDelayFb->setText(QString::number(p.delayFeedback));
        ui->lblLeftModType->setText(QString("MODULATION — %1").arg(modTypes.at(mType)));
        ui->barLeftModInt->setValue(p.modIntensity);   ui->valLeftModInt->setText(QString::number(p.modIntensity));
        ui->barLeftModRate->setValue(mRate);           ui->valLeftModRate->setText(QString::number(mRate));
    } else {
        ui->lblRightHeader->setText(headerText);
        ui->lblRightBadges->setText(badgesText);
        ui->barRightGain->setValue(p.gain);             ui->valRightGain->setText(QString::number(p.gain));
        ui->barRightVolume->setValue(p.volume);         ui->valRightVolume->setText(QString::number(p.volume));
        ui->barRightBass->setValue(p.bass);             ui->valRightBass->setText(QString::number(p.bass));
        ui->barRightMid->setValue(p.mid);               ui->valRightMid->setText(QString::number(p.mid));
        ui->barRightTreble->setValue(p.treble);         ui->valRightTreble->setText(QString::number(p.treble));
        ui->barRightResonance->setValue(p.resonance);   ui->valRightResonance->setText(QString::number(p.resonance));
        ui->barRightPresence->setValue(p.presence);     ui->valRightPresence->setText(QString::number(p.presence));
        ui->barRightReverb->setValue(p.reverb);         ui->valRightReverb->setText(QString::number(p.reverb));
        ui->barRightDelayLevel->setValue(p.delayLevel); ui->valRightDelayLevel->setText(QString::number(p.delayLevel));
        ui->barRightDelayTime->setValue(p.delayTime);   ui->valRightDelayTime->setText(QString("%1 ms").arg(delMs));
        ui->barRightDelayFb->setValue(p.delayFeedback); ui->valRightDelayFb->setText(QString::number(p.delayFeedback));
        ui->lblRightModType->setText(QString("MODULATION — %1").arg(modTypes.at(mType)));
        ui->barRightModInt->setValue(p.modIntensity);   ui->valRightModInt->setText(QString::number(p.modIntensity));
        ui->barRightModRate->setValue(mRate);           ui->valRightModRate->setText(QString::number(mRate));
    }
}
bool LibraryEditorDialog::eventFilter(QObject *obj, QEvent *event)
{
    auto handleDrop = [&](QListWidget *dst) -> bool {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto *de = static_cast<QDropEvent*>(event);
            if (de->source() == ui->listLeft || de->source() == ui->listRight) {
                de->setDropAction(Qt::CopyAction);
                de->accept();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *de = static_cast<QDropEvent*>(event);
            auto *src = qobject_cast<QListWidget*>(de->source());
            if (!src || (src != ui->listLeft && src != ui->listRight)) return false;

            de->setDropAction(Qt::CopyAction);
            de->accept();

            QListWidgetItem *targetItem = dst->itemAt(dst->viewport()->mapFrom(dst, de->position().toPoint()));
            int targetRow = targetItem ? dst->row(targetItem) : dst->currentRow();
            if (targetRow < 0) targetRow = 0;

            const QList<QListWidgetItem*> selected = src->selectedItems();
            if (selected.isEmpty()) return true;

            QList<int> rows;
            for (QListWidgetItem *it : selected) {
                int r = src->row(it);
                if (r >= 0 && r < 128 && !rows.contains(r)) rows.append(r);
            }
            std::sort(rows.begin(), rows.end());
            if (rows.isEmpty()) return true;

            bool srcIsLeft = (src == ui->listLeft);
            bool dstIsLeft = (dst == ui->listLeft);
            QVector<PresetData> &srcVec = srcIsLeft ? m_leftPresets : m_rightPresets;
            QVector<PresetData> &dstVec = dstIsLeft ? m_leftPresets : m_rightPresets;

            if (src == dst) {
                // CAS 1 : Réorganisation interne (A -> A ou B -> B) d'un ou plusieurs presets
                QVector<PresetData> movedPresets;
                for (int r : rows) {
                    movedPresets.append(srcVec[r]);
                }

                // Calcule la position d'insertion après retrait des éléments sélectionnés
                int insertPos = targetRow;
                for (int r : rows) {
                    if (r < targetRow) insertPos--;
                }

                // Retire les presets déplacés (de la fin vers le début pour garder les index valides)
                for (int i = rows.size() - 1; i >= 0; --i) {
                    srcVec.removeAt(rows[i]);
                }

                insertPos = std::clamp(insertPos, 0, static_cast<int>(srcVec.size()));
                for (int i = 0; i < movedPresets.size(); ++i) {
                    srcVec.insert(insertPos + i, movedPresets[i]);
                }

                // Renumérote 1..128
                for (int i = 0; i < srcVec.size(); ++i) {
                    srcVec[i].number = i + 1;
                }

                refreshList(dst, srcVec, dstIsLeft ? ui->searchLeft : ui->searchRight);
                dst->clearSelection();
                for (int i = 0; i < movedPresets.size() && (insertPos + i) < dst->count(); ++i) {
                    dst->item(insertPos + i)->setSelected(true);
                }
                dst->setCurrentRow(std::clamp(insertPos, 0, dst->count() - 1));
                markModified(dstIsLeft, true);
            } else {
                // CAS 2 : Copie croisée (A -> B ou B -> A) d'un ou plusieurs presets
                int countCopied = 0;
                for (int i = 0; i < rows.size(); ++i) {
                    int destIdx = targetRow + i;
                    if (destIdx >= 128) break;
                    dstVec[destIdx] = srcVec[rows[i]];
                    dstVec[destIdx].number = destIdx + 1;
                    countCopied++;
                }

                refreshList(dst, dstVec, dstIsLeft ? ui->searchLeft : ui->searchRight);
                dst->clearSelection();
                for (int i = 0; i < countCopied && (targetRow + i) < dst->count(); ++i) {
                    dst->item(targetRow + i)->setSelected(true);
                }
                dst->setCurrentRow(std::clamp(targetRow, 0, dst->count() - 1));
                markModified(dstIsLeft, true);
            }
            return true;
        }
        return false;
    };

    if (obj == ui->listLeft || obj == ui->listLeft->viewport()) {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn) {
            setActiveSide(Side::Left);
        }
        if (handleDrop(ui->listLeft)) return true;
    }
    if (obj == ui->listRight || obj == ui->listRight->viewport()) {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn) {
            setActiveSide(Side::Right);
        }
        if (handleDrop(ui->listRight)) return true;
    }

    if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_F2)     { onRename(); return true; }
        if (ke->key() == Qt::Key_Delete) { onInitPreset(); return true; }
    }

    return QDialog::eventFilter(obj, event);
}

void LibraryEditorDialog::refreshList(QListWidget *listWidget, QVector<PresetData> &presets, QLineEdit *searchBox)
{
    int prevRow = listWidget->currentRow();
    QString filter = searchBox ? searchBox->text().trimmed() : QString();

    listWidget->blockSignals(true);
    listWidget->clear();

    const QString slotsStr = "ABCD";
    const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};

    for (int i = 0; i < presets.size(); ++i) {
        presets[i].number = i + 1;
        bool isEmpty = presets[i].isEmptyDefault();
        QString label = isEmpty
                            ? QString("%1  [%2-%3]  —  %4")
                                  .arg(i + 1, 3, 10, QChar('0')).arg((i / 4) + 1).arg(slotsStr.at(i % 4))
                                  .arg(presets[i].name)
                            : QString("%1  [%2-%3]  —  %4   (%5)")
                                  .arg(i + 1, 3, 10, QChar('0')).arg((i / 4) + 1).arg(slotsStr.at(i % 4))
                                  .arg(presets[i].name).arg(channels.at(presets[i].channelIndex()));

        auto *item = new QListWidgetItem(label, listWidget);
        if (isEmpty) {
            item->setForeground(QBrush(QColor("#7f8c8d")));
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
        }
        if (!filter.isEmpty() && !label.contains(filter, Qt::CaseInsensitive)) {
            item->setHidden(true);
        }
    }

    if (prevRow >= 0 && prevRow < listWidget->count()) {
        listWidget->setCurrentRow(prevRow);
    }
    listWidget->blockSignals(false);
}

void LibraryEditorDialog::onOpenFile(bool isLeft)
{
    QString file = QFileDialog::getOpenFileName(this, isLeft ? "Open Library A" : "Open Library B",
                                                Gm40Storage::defaultLibraryDir(), "GM40 Files (*.gm40)");
    if (file.isEmpty()) return;

    auto &targetVec = isLeft ? m_leftPresets : m_rightPresets;
    if (!Gm40Storage::loadLibrary(file, targetVec)) {
        QMessageBox::warning(this, "Invalid Library File",
                             QString("Unable to load '%1'.\nThe file must contain 128 valid presets.")
                                 .arg(QFileInfo(file).fileName()));
        return;
    }

    if (isLeft) {
        m_leftPath = file;
        markModified(true, false);
        ui->lblLeftPath->setToolTip(file);
        refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
        if (ui->listLeft->count() > 0) ui->listLeft->setCurrentRow(0);
    } else {
        m_rightPath = file;
        markModified(false, false);
        ui->lblRightPath->setToolTip(file);
        refreshList(ui->listRight, m_rightPresets, ui->searchRight);
        if (ui->listRight->count() > 0) ui->listRight->setCurrentRow(0);
    }
}


void LibraryEditorDialog::onSaveFile(bool isLeft)
{
    QString &path = isLeft ? m_leftPath : m_rightPath;
    if (path.isEmpty() || path.startsWith(":/")) {
        onSaveAsFile(isLeft);
        return;
    }
    auto &vec = isLeft ? m_leftPresets : m_rightPresets;
    if (Gm40Storage::saveLibrary(path, vec)) {
        markModified(isLeft, false);
        if (isLeft) {
            emit librarySaved(m_leftPresets, m_leftPath);
            QMessageBox::information(this, "Library A Saved",
                                     QString("Library A saved to:\n%1\n\nActive bank and amplifier are being updated.").arg(m_leftPath));
        } else {
            QMessageBox::information(this, "Library B Saved", QString("Library B saved successfully to:\n%1").arg(m_rightPath));
        }
    }
}

void LibraryEditorDialog::onSaveAsFile(bool isLeft)
{
    QString &path = isLeft ? m_leftPath : m_rightPath;
    QString defaultName = isLeft ? "/custom_bank.gm40" : "/library_b.gm40";
    QString defaultPath = path.startsWith(":/") ? (Gm40Storage::defaultLibraryDir() + defaultName) : path;
    QString file = QFileDialog::getSaveFileName(this, isLeft ? "Save Library A As..." : "Save Library B As...",
                                                defaultPath, "GM40 Files (*.gm40)");
    if (file.isEmpty()) return;
    if (!file.endsWith(".gm40", Qt::CaseInsensitive)) file += ".gm40";

    auto &vec = isLeft ? m_leftPresets : m_rightPresets;
    if (Gm40Storage::saveLibrary(file, vec)) {
        path = file;
        markModified(isLeft, false);
        if (isLeft) {
            ui->lblLeftPath->setToolTip(file);
            emit librarySaved(m_leftPresets, m_leftPath);
            QMessageBox::information(this, "Library A Saved",
                                     QString("Library A saved to:\n%1\n\nActive bank and amplifier are being updated.").arg(file));
        } else {
            ui->lblRightPath->setToolTip(file);
            QMessageBox::information(this, "Library B Saved", QString("Library B saved successfully to:\n%1").arg(file));
        }
    }
}
void LibraryEditorDialog::onCreateNewLibrary()
{
    QMessageBox msg(this);
    msg.setWindowTitle("Create New Library (.gm40)");
    msg.setIcon(QMessageBox::Question);
    msg.setText("How would you like to initialize the new 128-preset library?");
    QPushButton *btnEmpty   = msg.addButton("Empty Library (128 Empty Presets)", QMessageBox::ActionRole);
    QPushButton *btnCopy    = msg.addButton("Copy an Existing Library...", QMessageBox::ActionRole);
    QPushButton *btnFactory = msg.addButton("From Factory Presets", QMessageBox::ActionRole);
    msg.addButton(QMessageBox::Cancel);
    msg.exec();

    QAbstractButton *clicked = msg.clickedButton();
    if (!clicked || clicked == msg.button(QMessageBox::Cancel)) return;

    QVector<PresetData> newPresets(128);
    if (clicked == btnEmpty) {
        for (int i = 0; i < 128; ++i) {
            PresetData def;
            def.number = i + 1;
            newPresets[i] = def;
        }
    } else if (clicked == btnCopy) {
        QString srcFile = QFileDialog::getOpenFileName(this, "Select Library to Copy", Gm40Storage::defaultLibraryDir(), "GM40 Files (*.gm40)");
        if (srcFile.isEmpty()) return;
        if (!Gm40Storage::loadLibrary(srcFile, newPresets)) {
            QMessageBox::warning(this, "Invalid Library File",
                                 QString("Unable to copy '%1'.\nThe file must contain 128 valid presets.").arg(QFileInfo(srcFile).fileName()));
            return;
        }
    } else if (clicked == btnFactory) {
        QString diskFactory = Gm40Storage::defaultLibraryDir() + "/factory.gm40";
        bool ok = QFile::exists(diskFactory)
                      ? Gm40Storage::loadLibrary(diskFactory, newPresets)
                      : Gm40Storage::loadLibrary(":/factory.gm40", newPresets);
        if (!ok) {
            QMessageBox::warning(this, "Factory Bank Error", "Unable to load factory presets.");
            return;
        }
    }

    QString destFile = QFileDialog::getSaveFileName(this, "Save New Library As...", Gm40Storage::defaultLibraryDir() + "/new_library.gm40", "GM40 Files (*.gm40)");
    if (destFile.isEmpty()) return;
    if (!destFile.endsWith(".gm40", Qt::CaseInsensitive)) destFile += ".gm40";

    if (!Gm40Storage::saveLibrary(destFile, newPresets)) return;

    QMessageBox targetMsg(this);
    targetMsg.setWindowTitle("Open Created Library");
    targetMsg.setText(QString("Library '%1' created.\nWhere would you like to load it?").arg(QFileInfo(destFile).fileName()));
    QPushButton *btnLoadA = targetMsg.addButton("Load into Library A (Left)", QMessageBox::ActionRole);
    QPushButton *btnLoadB = targetMsg.addButton("Load into Library B (Right)", QMessageBox::ActionRole);
    targetMsg.addButton("Don't Load", QMessageBox::RejectRole);
    targetMsg.exec();

    if (targetMsg.clickedButton() == btnLoadA) {
        m_leftPresets = newPresets;
        m_leftPath = destFile;
        markModified(true, false);
        ui->lblLeftPath->setToolTip(destFile);
        refreshList(ui->listLeft, m_leftPresets, ui->searchLeft);
        emit librarySaved(m_leftPresets, m_leftPath);
    } else if (targetMsg.clickedButton() == btnLoadB) {
        m_rightPresets = newPresets;
        m_rightPath = destFile;
        markModified(false, false);
        ui->lblRightPath->setToolTip(destFile);
        refreshList(ui->listRight, m_rightPresets, ui->searchRight);
    }
}

void LibraryEditorDialog::onTransferPresets(bool leftToRight)
{
    QListWidget *srcList = leftToRight ? ui->listLeft  : ui->listRight;
    QListWidget *dstList = leftToRight ? ui->listRight : ui->listLeft;
    auto &srcVec = leftToRight ? m_leftPresets  : m_rightPresets;
    auto &dstVec = leftToRight ? m_rightPresets : m_leftPresets;

    const QList<QListWidgetItem*> selected = srcList->selectedItems();
    if (selected.isEmpty()) return;

    QList<int> rows;
    for (QListWidgetItem *it : selected) rows.append(srcList->row(it));
    std::sort(rows.begin(), rows.end());

    int dstStart = dstList->currentRow();
    if (dstStart < 0) dstStart = rows.first();

    int offset = 0;
    for (int src : rows) {
        int dst = dstStart + offset;
        if (dst >= 128) break;
        if (src >= 0 && src < srcVec.size()) {
            dstVec[dst] = srcVec[src];
            dstVec[dst].number = dst + 1;
        }
        offset++;
    }

    refreshList(dstList, dstVec, leftToRight ? ui->searchRight : ui->searchLeft);
    dstList->setCurrentRow(std::min(dstStart, 127));
    markModified(!leftToRight, true);
}
void LibraryEditorDialog::onCopyInternal()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();
    QString bankName = isLeft ? "Library A" : "Library B";

    int src = list->currentRow();
    if (src < 0 || src >= presets.size()) return;

    PresetSelectorDialog dlg(presets, src, this);
    dlg.setWindowTitle(QString("[%1] Copy '%2' to which slot?").arg(bankName, presets[src].name));
    if (dlg.exec() == QDialog::Accepted) {
        int dst = dlg.selectedPresetIndex();
        if (dst >= 0 && dst < 128 && dst != src) {
            presets[dst] = presets[src];
            presets[dst].number = dst + 1;
            refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
            list->setCurrentRow(dst);
            markModified(isLeft, true);
        }
    }
}

void LibraryEditorDialog::onSwapInternal()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();
    QString bankName = isLeft ? "Library A" : "Library B";

    int src = list->currentRow();
    if (src < 0 || src >= presets.size()) return;

    PresetSelectorDialog dlg(presets, src, this);
    dlg.setWindowTitle(QString("[%1] Swap '%2' with which slot?").arg(bankName, presets[src].name));
    if (dlg.exec() == QDialog::Accepted) {
        int dst = dlg.selectedPresetIndex();
        if (dst >= 0 && dst < 128 && dst != src) {
            std::swap(presets[src], presets[dst]);
            presets[src].number = src + 1;
            presets[dst].number = dst + 1;
            refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
            list->setCurrentRow(dst);
            markModified(isLeft, true);
        }
    }
}

void LibraryEditorDialog::onMoveUp()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();

    const QList<QListWidgetItem*> selected = list->selectedItems();
    if (selected.isEmpty()) return;

    QList<int> rows;
    for (QListWidgetItem *it : selected) {
        int r = list->row(it);
        if (r >= 0 && r < presets.size() && !rows.contains(r)) rows.append(r);
    }
    std::sort(rows.begin(), rows.end());
    if (rows.isEmpty() || rows.first() <= 0) return;

    for (int r : rows) {
        std::swap(presets[r], presets[r - 1]);
        presets[r].number = r + 1;
        presets[r - 1].number = r;
    }

    int cur = list->currentRow();
    refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
    list->clearSelection();
    for (int r : rows) {
        if (r - 1 >= 0 && r - 1 < list->count()) {
            list->item(r - 1)->setSelected(true);
        }
    }
    if (cur > 0 && cur - 1 < list->count()) {
        list->setCurrentRow(cur - 1);
    }
    markModified(isLeft, true);
}

void LibraryEditorDialog::onMoveDown()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();

    const QList<QListWidgetItem*> selected = list->selectedItems();
    if (selected.isEmpty()) return;

    QList<int> rows;
    for (QListWidgetItem *it : selected) {
        int r = list->row(it);
        if (r >= 0 && r < presets.size() && !rows.contains(r)) rows.append(r);
    }
    std::sort(rows.begin(), rows.end());
    if (rows.isEmpty() || rows.last() + 1 >= presets.size()) return;

    // Parcours en ordre inverse (du bas vers le haut) pour ne pas écraser les éléments suivants
    for (int i = rows.size() - 1; i >= 0; --i) {
        int r = rows[i];
        std::swap(presets[r], presets[r + 1]);
        presets[r].number = r + 1;
        presets[r + 1].number = r + 2;
    }

    int cur = list->currentRow();
    refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
    list->clearSelection();
    for (int r : rows) {
        if (r + 1 >= 0 && r + 1 < list->count()) {
            list->item(r + 1)->setSelected(true);
        }
    }
    if (cur >= 0 && cur + 1 < list->count()) {
        list->setCurrentRow(cur + 1);
    }
    markModified(isLeft, true);
}



QString LibraryEditorDialog::promptPresetName(const QString &title, const QString &label, const QString &initial, bool *ok)
{
    QInputDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setLabelText(label);
    dlg.setTextValue(initial);
    if (auto *edit = dlg.findChild<QLineEdit*>()) {
        edit->setMaxLength(64);
    }
    bool accepted = (dlg.exec() == QDialog::Accepted);
    if (ok) *ok = accepted;
    return accepted ? dlg.textValue().trimmed() : QString();
}

void LibraryEditorDialog::onRename()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();
    QString bankName = isLeft ? "Library A" : "Library B";

    const QList<QListWidgetItem*> selected = list->selectedItems();
    if (selected.isEmpty()) return;

    QList<int> rows;
    for (QListWidgetItem *it : selected) {
        int r = list->row(it);
        if (r >= 0 && r < presets.size() && !rows.contains(r)) rows.append(r);
    }
    std::sort(rows.begin(), rows.end());
    if (rows.isEmpty()) return;

    if (rows.size() == 1) {
        int row = rows.first();
        bool ok = false;
        QString newName = promptPresetName(QString("Rename Preset (%1)").arg(bankName),
                                           QString("New name for slot #%1 (max 64 chars):").arg(row + 1),
                                           presets[row].name, &ok);
        if (ok && !newName.isEmpty()) {
            presets[row].name = newName.left(64).trimmed();
            refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
            list->setCurrentRow(row);
            markModified(isLeft, true);
        }
    } else {
        bool ok = false;
        QString baseName = promptPresetName(QString("Batch Rename (%1 presets in %2)").arg(rows.size()).arg(bankName),
                                            QString("Base name (will be numbered 1 to %1):").arg(rows.size()),
                                            presets[rows.first()].name, &ok);
        if (ok && !baseName.isEmpty()) {
            for (int i = 0; i < rows.size(); ++i) {
                QString suffix = QString(" %1").arg(i + 1);
                presets[rows[i]].name = baseName.left(64 - suffix.length()).trimmed() + suffix;
            }

            int cur = list->currentRow();
            refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
            list->clearSelection();
            for (int r : rows) {
                if (r >= 0 && r < list->count()) {
                    list->item(r)->setSelected(true);
                }
            }
            if (cur >= 0 && cur < list->count()) {
                list->setCurrentRow(cur);
            }
            markModified(isLeft, true);
        }
    }
}



void LibraryEditorDialog::onInitPreset()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();

    const QList<QListWidgetItem*> selected = list->selectedItems();
    if (selected.isEmpty()) return;

    auto reply = QMessageBox::question(this, "Clear Presets",
                                       QString("Reset %1 selected preset(s) to default 'Empty preset'?").arg(selected.size()),
                                       QMessageBox::Yes | QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    for (QListWidgetItem *it : selected) {
        int r = list->row(it);
        if (r >= 0 && r < presets.size()) {
            PresetData def;
            def.number = r + 1;
            presets[r] = def;
        }
    }
    int cur = list->currentRow();
    refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
    if (cur >= 0) list->setCurrentRow(cur);
    markModified(isLeft, true);
}

void LibraryEditorDialog::onExportPreset()
{
    QListWidget *list = activeListWidget();
    const auto &presets = activePresets();

    int row = list->currentRow();
    if (row < 0 || row >= presets.size()) return;

    const PresetData &p = presets[row];
    QString safeName = p.name;
    safeName.replace(QRegularExpression("[^a-zA-Z0-9_-]"), "_");
    if (safeName.isEmpty()) safeName = QString("Preset_%1").arg(row + 1);

    QString file = QFileDialog::getSaveFileName(this,
                                                "Export Single Preset",
                                                Gm40Storage::defaultLibraryDir() + "/" + safeName + ".gmp",
                                                "GM40 Single Preset (*.gmp)");
    if (file.isEmpty()) return;
    if (!file.endsWith(".gmp", Qt::CaseInsensitive)) file += ".gmp";

    if (!Gm40Storage::saveSinglePreset(file, p)) {
        QMessageBox::warning(this, "Export Error", "Unable to write preset file to disk.");
        return;
    }

    QMessageBox::information(this, "Preset Exported",
                             QString("Preset '%1' exported successfully to:\n%2").arg(p.name, file));
}

void LibraryEditorDialog::onImportPreset()
{
    bool isLeft = (m_activeSide == Side::Left);
    QListWidget *list = activeListWidget();
    auto &presets = activePresets();
    QString bankName = isLeft ? "Library A" : "Library B";

    int row = list->currentRow();
    if (row < 0 || row >= presets.size()) return;

    QString file = QFileDialog::getOpenFileName(this,
                                                QString("Import Single Preset into %1").arg(bankName),
                                                Gm40Storage::defaultLibraryDir(),
                                                "GM40 Single Preset (*.gmp)");
    if (file.isEmpty()) return;

    auto reply = QMessageBox::question(this,
                                       "Import Preset",
                                       QString("Overwrite %1 slot #%2 (%3) with '%4'?")
                                           .arg(bankName)
                                           .arg(row + 1)
                                           .arg(presets[row].name)
                                           .arg(QFileInfo(file).fileName()),
                                       QMessageBox::Yes | QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    PresetData imported = presets[row];
    imported.number = row + 1;

    if (!Gm40Storage::loadSinglePreset(file, imported)) {
        QMessageBox::warning(this, "Import Error", "Unable to read the selected .gmp file.");
        return;
    }

    presets[row] = imported;
    refreshList(list, presets, isLeft ? ui->searchLeft : ui->searchRight);
    list->setCurrentRow(row);
    markModified(isLeft, true);
}