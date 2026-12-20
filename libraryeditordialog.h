#ifndef LIBRARYEDITORDIALOG_H
#define LIBRARYEDITORDIALOG_H

#include <QDialog>
#include <QVector>
#include <QListWidget>
#include <QLineEdit>
#include "presetdata.h"

namespace Ui {
class LibraryEditorDialog;
}

class LibraryEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LibraryEditorDialog(const QVector<PresetData> &initialPresets,
                                 const QString &activeLibraryPath,
                                 QWidget *parent = nullptr);
    ~LibraryEditorDialog();

    enum class Side { Left, Right };

signals:
    void auditionPresetRequested(const PresetData &preset);
    void librarySaved(const QVector<PresetData> &presets, const QString &filePath);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void done(int r) override;

private:
    Ui::LibraryEditorDialog *ui;

    QString promptPresetName(const QString &title, const QString &label, const QString &initial, bool *ok);

    QVector<PresetData> m_leftPresets;
    QVector<PresetData> m_rightPresets;
    QString m_leftPath;
    QString m_rightPath;

    Side m_activeSide = Side::Left;
    bool m_leftDirty = false;
    bool m_rightDirty = false;

    void markModified(bool isLeft, bool dirty);
    void setActiveSide(Side side);
    void updateInspector(bool isLeft, const PresetData &p);
    void refreshList(QListWidget *listWidget, QVector<PresetData> &presets, QLineEdit *searchBox);

    QVector<PresetData>& activePresets();
    QListWidget* activeListWidget() const;

    void onOpenFile(bool isLeft);
    void onSaveFile(bool isLeft);
    void onSaveAsFile(bool isLeft);
    void onCreateNewLibrary();
    void onTransferPresets(bool leftToRight);
    void onCopyInternal();
    void onSwapInternal();
    void onMoveUp();
    void onMoveDown();
    void onRename();
    void onInitPreset();
    void onExportPreset();
    void onImportPreset();
};

#endif // LIBRARYEDITORDIALOG_H
