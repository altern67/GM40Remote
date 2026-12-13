#include "presetselectordialog.h"
#include "ui_presetselectordialog.h"

#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QBrush>
#include <QFont>

PresetSelectorDialog::PresetSelectorDialog(const QVector<PresetData> &presets, int currentPreset, QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::PresetSelectorDialog)
{
    ui->setupUi(this);

    const QString slotsStr = "ABCD";
    const QStringList channels = {"Clean", "Crunch", "Lead", "Ultra"};

    for (int i = 0; i < presets.size(); ++i) {
        const PresetData &p = presets.at(i);
        int bank = (i / 4) + 1;
        int slotIdx = i % 4;
        bool isEmpty = p.isEmptyDefault();

        QString label = isEmpty
                            ? QString("%1  [%2-%3]  —  %4")
                                  .arg(i + 1, 3, 10, QChar('0'))
                                  .arg(bank)
                                  .arg(slotsStr.at(slotIdx))
                                  .arg(p.name)
                            : QString("%1  [%2-%3]  —  %4   (%5)")
                                  .arg(i + 1, 3, 10, QChar('0'))
                                  .arg(bank)
                                  .arg(slotsStr.at(slotIdx))
                                  .arg(p.name)
                                  .arg(channels.at(p.channelIndex()));

        auto *item = new QListWidgetItem(label, ui->presetListWidget);
        item->setData(Qt::UserRole, i);

        if (isEmpty) {
            item->setForeground(QBrush(QColor("#7f8c8d")));
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
        }
    }

    if (currentPreset >= 0 && currentPreset < ui->presetListWidget->count()) {
        ui->presetListWidget->setCurrentRow(currentPreset);
        ui->presetListWidget->scrollToItem(ui->presetListWidget->item(currentPreset), QAbstractItemView::PositionAtCenter);
    }

    connect(ui->searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        const QString query = text.trimmed();
        for (int i = 0; i < ui->presetListWidget->count(); ++i) {
            QListWidgetItem *item = ui->presetListWidget->item(i);
            bool matches = query.isEmpty() || item->text().contains(query, Qt::CaseInsensitive);
            item->setHidden(!matches);
        }
    });

    connect(ui->presetListWidget, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (item && !item->isHidden()) {
            accept();
        }
    });
}

PresetSelectorDialog::~PresetSelectorDialog()
{
    delete ui;
}

int PresetSelectorDialog::selectedPresetIndex() const
{
    QListWidgetItem *current = ui->presetListWidget->currentItem();
    if (current && !current->isHidden()) {
        return current->data(Qt::UserRole).toInt();
    }
    return -1;
}
