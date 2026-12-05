#ifndef LIBRARYEDITORDIALOG_H
#define LIBRARYEDITORDIALOG_H

#include <QDialog>
#include <QVector>
#include <QListWidget>
#include <QLineEdit>
#include "mainwindow.h"

namespace Ui {
class LibraryEditorDialog;
}

class LibraryEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LibraryEditorDialog(const QVector<PresetData> &activePresets,
                                 const QString &activeLibraryPath,
                                 QWidget *parent = nullptr);
    ~LibraryEditorDialog();

    QVector<PresetData> modifiedPresets() const { return m_leftPresets; }
    QString currentLibraryPath() const { return m_leftPath; }

signals:
    void auditionPresetRequested(const PresetData &preset);
    void librarySaved(const QVector<PresetData> &presets, const QString &filePath);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void done(int r) override;

private slots:
    void onOpenFile(bool isLeft);
    void onSaveFile(bool isLeft);
    void onSaveAsFile(bool isLeft);
    void onTransferPresets(bool leftToRight);
    void onCopyInternal();
    void onSwapInternal();
    void onMoveUp();
    void onMoveDown();
    void onRename();
    void onInitPreset();
    void onCreateNewLibrary();
    void onExportPreset();
    void onImportPreset();



private:
    enum class Side { Left, Right };

    Ui::LibraryEditorDialog *ui;
    QVector<PresetData> m_leftPresets;
    QVector<PresetData> m_rightPresets;
    QString m_leftPath;
    QString m_rightPath;
    Side m_activeSide = Side::Left;

    bool m_leftDirty = false;
    bool m_rightDirty = false;

    void markModified(bool isLeft, bool dirty = true);
    void setActiveSide(Side side);
    QVector<PresetData>& activePresets();
    QListWidget* activeListWidget() const;
    void updateInspector(bool isLeft, const PresetData &p);
    void refreshList(QListWidget *listWidget, QVector<PresetData> &presets, QLineEdit *searchBox);
    bool loadGm40FromFile(const QString &filePath, QVector<PresetData> &targetList);
    bool saveGm40ToFile(const QString &filePath, const QVector<PresetData> &sourceList);
};

#endif // LIBRARYEDITORDIALOG_H
