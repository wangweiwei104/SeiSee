#ifndef BATCHSCREENSHOTDIALOG_H
#define BATCHSCREENSHOTDIALOG_H

#include <QByteArray>
#include <QDialog>
#include <QFlags>
#include <QStringList>
#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

struct BatchScreenshotOptions
{
    enum NameField {
        ViewRange = 0x01,
        Filter = 0x02,
        Display = 0x04,
        Gain = 0x08,
        Normalize = 0x10,
        Delay = 0x20,
        TimeLines = 0x40,
        Timestamp = 0x80,
        Dpi = 0x100
    };
    Q_DECLARE_FLAGS(NameFields, NameField)

    NameFields nameFields = ViewRange;
    QString directory;
    QString timestamp;
    QByteArray format = "png";
    int dpi = 300;
};

struct BatchScreenshotSettings
{
    bool enabled = false;
    QStringList files;
    BatchScreenshotOptions options;
};

class BatchScreenshotDialog : public QDialog
{
    Q_OBJECT

public:
    BatchScreenshotDialog(const QString &directory, const QStringList &files,
                          const QStringList &comparisonFiles,
                          const QString &currentFile,
                          const BatchScreenshotSettings &settings, QWidget *parent);
    static int fileType(const QString &path);
    static QStringList folderFiles(const QString &directory);

    void setCurrentFile(const QString &path);
    void setExportStatus(const QString &status);
    BatchScreenshotSettings settings() const;

signals:
    void exportRequested(const QStringList &files, const BatchScreenshotOptions &options);

private:
    void addFiles(const QStringList &files, bool checked);
    void updateControls();
    bool validateOutputFolder();

    QCheckBox *m_batch;
    QCheckBox *m_selectAll;
    QPushButton *m_importComparison;
    QPushButton *m_loadFolder;
    QListWidget *m_files;
    QLineEdit *m_directory;
    QComboBox *m_format;
    QComboBox *m_dpi;
    QLabel *m_status;
    QPushButton *m_ok;
    QPushButton *m_apply;
    QPushButton *m_cancel;
    QVector<QPair<BatchScreenshotOptions::NameField, QCheckBox *>> m_nameFields;
    const QStringList m_comparisonFiles;
    QString m_currentFile;
};

#endif
