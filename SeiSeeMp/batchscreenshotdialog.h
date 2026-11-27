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
class QProgressBar;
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

    NameFields nameFields;
    QString directory;
    QString timestamp;
    QByteArray format;
    int dpi;
};

class BatchScreenshotDialog : public QDialog
{
    Q_OBJECT

public:
    BatchScreenshotDialog(const QString &directory, const QStringList &files,
                          const QStringList &comparisonFiles,
                          const QString &currentFile, QWidget *parent);
    static int fileType(const QString &path);
    static QStringList folderFiles(const QString &directory);

    void setCurrentFile(const QString &path);
    void finishItem(bool cancelled, const QString &error);

public slots:
    void reject() override;

signals:
    void captureRequested(const QString &path, const BatchScreenshotOptions &options);
    void cancellationRequested();

private:
    void addFiles(const QStringList &files, bool checked);
    void updateControls();
    void start(bool closeOnSuccess);
    void next();
    void finish();

    QCheckBox *m_batch;
    QCheckBox *m_selectAll;
    QPushButton *m_importComparison;
    QPushButton *m_loadFolder;
    QListWidget *m_files;
    QWidget *m_output;
    QLineEdit *m_directory;
    QComboBox *m_format;
    QComboBox *m_dpi;
    QLabel *m_status;
    QProgressBar *m_progress;
    QPushButton *m_ok;
    QPushButton *m_apply;
    QPushButton *m_cancel;
    QVector<QPair<BatchScreenshotOptions::NameField, QCheckBox *>> m_nameFields;
    const QStringList m_comparisonFiles;
    QString m_currentFile;

    BatchScreenshotOptions m_options;
    QStringList m_pending;
    QStringList m_errors;
    int m_index = 0;
    int m_saved = 0;
    bool m_running = false;
    bool m_cancelled = false;
    bool m_closeOnSuccess = false;
};

#endif
