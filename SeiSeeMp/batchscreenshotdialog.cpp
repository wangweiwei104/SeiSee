#include "batchscreenshotdialog.h"
#include "util2.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QImageWriter>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QString fileKey(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    QString key = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return key;
}
}

BatchScreenshotDialog::BatchScreenshotDialog(const QString &directory,
                                             const QStringList &files,
                                             const QStringList &comparisonFiles,
                                             const QString &currentFile,
                                             QWidget *parent)
    : QDialog(parent)
    , m_comparisonFiles(comparisonFiles)
    , m_currentFile(currentFile)
{
    setObjectName("batchScreenshotDialog");
    setWindowTitle(tr("Batch Screenshots"));
    resize(560, 520);
    setStyleSheet(QStringLiteral(
        "#batchScreenshotDialog QPushButton {"
        " border: 1px solid #c4c9d0; border-radius: 4px; padding: 4px 9px; }"
        "#batchScreenshotDialog QPushButton:disabled { border-color: #dedfe2; }"));
    auto *layout = new QVBoxLayout(this);

    auto *input = new QGroupBox(tr("Input"), this);
    auto *inputLayout = new QVBoxLayout(input);
    m_batch = new QCheckBox(tr("Batch"), input);
    m_batch->setChecked(true);
    m_batch->setToolTip(tr("Turn off to capture only the open file."));
    inputLayout->addWidget(m_batch);

    auto *inputActions = new QHBoxLayout;
    m_selectAll = new QCheckBox(tr("Select all"), input);
    m_selectAll->setObjectName("screenshotSelectAll");
    inputActions->addWidget(m_selectAll);
    inputActions->addStretch();
    m_importComparison = new QPushButton(tr("From Compare"), input);
    m_importComparison->setObjectName("screenshotFromCompare");
    m_loadFolder = new QPushButton(tr("Load Folder…"), input);
    inputActions->addWidget(m_importComparison);
    inputActions->addWidget(m_loadFolder);
    inputLayout->addLayout(inputActions);

    m_files = new QListWidget(input);
    m_files->setObjectName("screenshotInputFiles");
    m_files->setAccessibleName(tr("Input seismic files"));
    m_files->setSelectionMode(QAbstractItemView::NoSelection);
    m_files->setMinimumHeight(125);
    inputLayout->addWidget(m_files);
    layout->addWidget(input, 1);

    auto *output = new QGroupBox(tr("Output"), this);
    m_output = output;
    auto *outputLayout = new QGridLayout(output);
    auto *nameLabel = new QLabel(tr("Name"), output);
    nameLabel->setToolTip(tr("Checked fields are appended to the image filename."));
    outputLayout->addWidget(nameLabel, 0, 0, Qt::AlignTop);
    auto *nameLayout = new QGridLayout;
    const QPair<BatchScreenshotOptions::NameField, QString> labels[] = {
        {BatchScreenshotOptions::ViewRange, tr("Visible range")},
        {BatchScreenshotOptions::Filter, tr("Filter")},
        {BatchScreenshotOptions::Timestamp, tr("Timestamp")},
        {BatchScreenshotOptions::Display, tr("Display mode")},
        {BatchScreenshotOptions::Gain, tr("AGC")},
        {BatchScreenshotOptions::Normalize, tr("Normalization")},
        {BatchScreenshotOptions::Delay, tr("Recording delay")},
        {BatchScreenshotOptions::TimeLines, tr("Time lines")},
        {BatchScreenshotOptions::Dpi, tr("DPI")}
    };
    for (const auto &entry : labels) {
        auto *box = new QCheckBox(entry.second, output);
        box->setChecked(entry.first == BatchScreenshotOptions::ViewRange);
        box->setToolTip(nameLabel->toolTip());
        const int index = m_nameFields.size();
        nameLayout->addWidget(box, index / 3, index % 3);
        m_nameFields.append(qMakePair(entry.first, box));
    }
    outputLayout->addLayout(nameLayout, 0, 1, 1, 2);
    outputLayout->setColumnStretch(1, 1);

    m_format = new QComboBox(output);
    m_format->setObjectName("screenshotFormat");
    const auto writers = QImageWriter::supportedImageFormats();
    for (const QByteArray &format : {QByteArray("png"), QByteArray("jpg"),
                                      QByteArray("tiff")}) {
        if (writers.contains(format))
            m_format->addItem(QString::fromLatin1(format.toUpper()), format);
    }
    auto *formatLabel = new QLabel(tr("Format"), output);
    formatLabel->setBuddy(m_format);
    outputLayout->addWidget(formatLabel, 1, 0);
    outputLayout->addWidget(m_format, 1, 1, Qt::AlignLeft);

    m_dpi = new QComboBox(output);
    m_dpi->setObjectName("screenshotDpi");
    for (const int dpi : {300, 600, 900})
        m_dpi->addItem(QString::number(dpi), dpi);
    auto *dpiLabel = new QLabel(tr("DPI"), output);
    dpiLabel->setBuddy(m_dpi);
    outputLayout->addWidget(dpiLabel, 2, 0);
    outputLayout->addWidget(m_dpi, 2, 1, Qt::AlignLeft);

    m_directory = new QLineEdit(QDir::toNativeSeparators(directory), output);
    m_directory->setObjectName("screenshotOutputDirectory");
    m_directory->setCursorPosition(0);
    m_directory->setToolTip(m_directory->text());
    connect(m_directory, &QLineEdit::textChanged, m_directory, &QLineEdit::setToolTip);
    auto *folderLabel = new QLabel(tr("Folder"), output);
    folderLabel->setBuddy(m_directory);
    auto *browse = new QPushButton(tr("Browse…"), output);
    outputLayout->addWidget(folderLabel, 3, 0);
    outputLayout->addWidget(m_directory, 3, 1);
    outputLayout->addWidget(browse, 3, 2);
    layout->addWidget(output);

    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    m_progress = new QProgressBar(this);
    m_progress->hide();
    layout->addWidget(m_progress);
    auto *actions = new QHBoxLayout;
    actions->addStretch();
    m_ok = new QPushButton(tr("OK"), this);
    m_ok->setObjectName("screenshotOk");
    m_ok->setDefault(true);
    actions->addWidget(m_ok);
    m_apply = new QPushButton(tr("Apply"), this);
    m_apply->setObjectName("screenshotApply");
    m_apply->setToolTip(tr("Export and keep this dialog open."));
    actions->addWidget(m_apply);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setObjectName("screenshotCancel");
    actions->addWidget(m_cancel);
    layout->addLayout(actions);

    connect(m_batch, &QCheckBox::toggled, this, [this]() { updateControls(); });
    connect(m_selectAll, &QCheckBox::clicked, this, [this]() {
        const auto state = m_selectAll->checkState() == Qt::Unchecked
                               ? Qt::Unchecked : Qt::Checked;
        const QSignalBlocker blocker(m_files);
        for (int row = 0; row < m_files->count(); ++row)
            m_files->item(row)->setCheckState(state);
        updateControls();
    });
    connect(m_files, &QListWidget::itemChanged, this,
            [this]() { updateControls(); });
    connect(m_importComparison, &QPushButton::clicked, this,
            [this]() { addFiles(m_comparisonFiles, true); });
    connect(m_loadFolder, &QPushButton::clicked, this, [this, directory]() {
        const QString path = QFileDialog::getExistingDirectory(
            this, tr("Load Seismic Files from Folder"), directory);
        if (path.isEmpty())
            return;
        const QStringList files = folderFiles(path);
        if (files.isEmpty()) {
            QMessageBox::information(this, windowTitle(),
                                     tr("No seismic files were found in this folder."));
            return;
        }
        addFiles(files, false);
    });
    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getExistingDirectory(
            this, tr("Choose Output Folder"), m_directory->text());
        if (!path.isEmpty()) {
            m_directory->setText(QDir::toNativeSeparators(path));
            m_directory->setCursorPosition(0);
        }
    });
    connect(m_ok, &QPushButton::clicked, this, [this]() { start(true); });
    connect(m_apply, &QPushButton::clicked, this, [this]() { start(false); });
    connect(m_cancel, &QPushButton::clicked, this, &BatchScreenshotDialog::reject);
    addFiles(files, false);
}

int BatchScreenshotDialog::fileType(const QString &path)
{
    const QByteArray encodedPath = QFile::encodeName(path);
    int swap = 0, cgg = 0, junk = 0;
    if (is_cst_f(encodedPath.constData()))
        return 3;
    if (is_segy_f(encodedPath.constData(), swap, cgg, junk) == 1)
        return 1;
    if (is_su_f(encodedPath.constData(), swap))
        return 2;
    return 0;
}

QStringList BatchScreenshotDialog::folderFiles(const QString &directory)
{
    QStringList paths;
    const auto entries = QDir(directory).entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        const QString suffix = entry.suffix().toLower();
        if (suffix == "sgy" || suffix == "segy" || suffix == "su" ||
            suffix == "cst" || fileType(entry.absoluteFilePath())) {
            paths.append(entry.absoluteFilePath());
        }
    }
    return paths;
}

void BatchScreenshotDialog::addFiles(const QStringList &files, bool checked)
{
    const QSignalBlocker blocker(m_files);
    QHash<QString, QListWidgetItem *> existing;
    for (int row = 0; row < m_files->count(); ++row) {
        auto *item = m_files->item(row);
        existing.insert(item->data(Qt::UserRole + 1).toString(), item);
    }
    for (const QString &path : files) {
        const QString key = fileKey(path);
        auto *item = existing.value(key);
        if (!item) {
            item = new QListWidgetItem(QFileInfo(path).fileName(), m_files);
            item->setData(Qt::UserRole, path);
            item->setData(Qt::UserRole + 1, key);
            item->setToolTip(QDir::toNativeSeparators(path));
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable |
                           Qt::ItemIsSelectable);
            item->setCheckState(Qt::Unchecked);
            existing.insert(key, item);
        }
        if (checked)
            item->setCheckState(Qt::Checked);
    }
    updateControls();
}

void BatchScreenshotDialog::updateControls()
{
    const bool batch = m_batch->isChecked() && !m_running;
    m_batch->setEnabled(!m_running);
    m_files->setEnabled(batch);
    m_selectAll->setEnabled(batch && m_files->count() > 0);
    m_importComparison->setEnabled(batch && !m_comparisonFiles.isEmpty());
    m_loadFolder->setEnabled(batch);
    m_output->setEnabled(!m_running);
    int checked = 0;
    for (int row = 0; row < m_files->count(); ++row)
        checked += (m_files->item(row)->checkState() == Qt::Checked);
    Qt::CheckState state = Qt::Unchecked;
    if (checked > 0)
        state = checked == m_files->count() ? Qt::Checked : Qt::PartiallyChecked;
    m_selectAll->setCheckState(state);
    const bool hasInput = m_batch->isChecked() ? checked > 0 : !m_currentFile.isEmpty();
    const bool canExport = !m_running && hasInput && m_format->count() > 0;
    m_ok->setEnabled(canExport);
    m_apply->setEnabled(canExport);
}

void BatchScreenshotDialog::start(bool closeOnSuccess)
{
    if (m_running)
        return;
    const QFileInfo output(m_directory->text().trimmed());
    if (!output.isDir()) {
        QMessageBox::warning(this, windowTitle(), tr("Choose an existing output folder."));
        return;
    }

    m_pending.clear();
    if (m_batch->isChecked()) {
        for (int row = 0; row < m_files->count(); ++row) {
            auto *item = m_files->item(row);
            if (item->checkState() == Qt::Checked)
                m_pending.append(item->data(Qt::UserRole).toString());
        }
    } else if (!m_currentFile.isEmpty()) {
        m_pending.append(m_currentFile);
    }
    if (m_pending.isEmpty())
        return;

    m_options.directory = output.absoluteFilePath();
    m_options.nameFields = {};
    for (const auto &entry : m_nameFields) {
        if (entry.second->isChecked())
            m_options.nameFields |= entry.first;
    }
    m_options.format = m_format->currentData().toByteArray();
    m_options.dpi = m_dpi->currentData().toInt();
    m_options.timestamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");

    m_closeOnSuccess = closeOnSuccess;
    m_running = true;
    m_cancelled = false;
    m_index = 0;
    m_saved = 0;
    m_errors.clear();
    m_progress->setRange(0, m_pending.size());
    m_progress->setValue(0);
    m_progress->show();
    updateControls();
    QTimer::singleShot(0, this, &BatchScreenshotDialog::next);
}

void BatchScreenshotDialog::next()
{
    if (m_cancelled || m_index == m_pending.size()) {
        finish();
        return;
    }
    const QString &path = m_pending.at(m_index);
    m_status->setText(tr("Exporting %1 of %2 · %3")
                          .arg(m_index + 1).arg(m_pending.size())
                          .arg(QFileInfo(path).fileName()));
    emit captureRequested(path, m_options);
}

void BatchScreenshotDialog::setCurrentFile(const QString &path)
{
    m_currentFile = path;
}

void BatchScreenshotDialog::finishItem(bool cancelled, const QString &error)
{
    if (!m_running)
        return;
    if (cancelled) {
        m_cancelled = true;
    } else {
        if (error.isEmpty())
            ++m_saved;
        else
            m_errors.append(tr("%1 — %2").arg(QDir::toNativeSeparators(m_pending.at(m_index)), error));
        m_progress->setValue(++m_index);
    }
    QTimer::singleShot(0, this, &BatchScreenshotDialog::next);
}

void BatchScreenshotDialog::finish()
{
    m_running = false;
    m_progress->hide();
    m_cancel->setEnabled(true);
    updateControls();
    const QString summary = tr("Saved %1 of %2 images to %3.")
                                .arg(m_saved).arg(m_pending.size())
                                .arg(QDir::toNativeSeparators(m_options.directory));
    m_status->setText(m_cancelled ? tr("Cancelled. %1").arg(summary) : summary);
    if (!m_errors.isEmpty()) {
        QMessageBox report(QMessageBox::Warning, windowTitle(),
                           tr("%1 file(s) failed to export. %2").arg(m_errors.size()).arg(summary),
                           QMessageBox::Ok, this);
        report.setTextFormat(Qt::PlainText);
        report.setDetailedText(m_errors.join('\n'));
        report.exec();
    } else if (m_closeOnSuccess && !m_cancelled) {
        accept();
    }
}

void BatchScreenshotDialog::reject()
{
    if (!m_running) {
        QDialog::reject();
        return;
    }
    m_cancelled = true;
    m_cancel->setEnabled(false);
    m_status->setText(tr("Cancelling…"));
    emit cancellationRequested();
}
