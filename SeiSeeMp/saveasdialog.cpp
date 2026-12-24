#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QThread>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <cmath>

#include "Toast.h"
#include "gfxstyle.h"
#include "saveasdialog.h"
#include "ui_saveasdialog.h"

SaveAsDialog::SaveAsDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::SaveAsDialog)
{
    ui->setupUi(this);
    ui->splitter->setChildrenCollapsible(false);
    setupSortPage();
    // QFont labelFont = QApplication::font();
    // labelFont.setPointSizeF(GfxStyle::SaveAsLabelFontPointSize);
    // ui->label_2->setFont(labelFont);
    // ui->label_3->setFont(labelFont);
    // ui->label_4->setFont(labelFont);
    // ui->label_5->setFont(labelFont);
    // ui->label_6->setFont(labelFont);
    // ui->label_7->setFont(labelFont);
    // ui->label_8->setFont(labelFont);

    hdrListGrid.setRowCount(0);
    hdrListGrid.setColCount(2);
    hdrListGrid.verticalHeader()->setVisible(false);
    hdrListGrid.setColLabel(0, "Name");
    hdrListGrid.setColLabel(1, "Description");
    hdrListGrid.setColWidthInCharacters(
        0, GfxStyle::HeaderNameCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    hdrListGrid.setColWidth(1, GfxStyle::HiddenTableColumnWidth);

    QVBoxLayout *hdrListCkLayout = new QVBoxLayout;
    hdrListCkLayout->setMargin(GfxStyle::CompactLayoutMargin);
    hdrListCkLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    hdrListCkLayout->addWidget(&hdrListGrid);
    ui->hdrBox->setLayout(hdrListCkLayout);

    running = false;

    connect(&hdrListGrid, SIGNAL(rowEvent(int, int)), this,
            SLOT(hdrListEvent(int, int)));
}

SaveAsDialog::~SaveAsDialog()
{
    delete ui;
}

void SaveAsDialog::setupSortPage()
{
    auto *layout = new QVBoxLayout(ui->tabHeaders);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setMinimumHeight(160);
    auto *form = new QWidget;
    auto *grid = new QGridLayout(form);
    scroll->setWidget(form);
    layout->addWidget(scroll);
    grid->setContentsMargins(0, 6, 0, 0);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(3);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    auto label = [&](int line, const QString &text) {
        auto *cell = new QLabel(text);
        cell->setMargin(4);
        cell->setStyleSheet("background:#f4f6f7; color:#25353b;");
        grid->addWidget(cell, line, 0);
        return cell;
    };
    const QStringList ordinal = {tr("First"), tr("Second"), tr("Third"),
                                 tr("Fourth"), tr("Fifth")};
    label(0, tr("Input filename"));
    sourceName = new QLineEdit;
    sourceName->setReadOnly(true);
    sourceName->setFocusPolicy(Qt::NoFocus);
    grid->addWidget(sourceName, 0, 1, 1, 3);
    for (int i = 0; i < TraceSortKey::MaxKeys; ++i) {
        const int n = i + 1;
        const int line = 2 * i + 1;
        auto &row = sortRows[i];
        auto *code = label(line, tr("%1 keyword code").arg(ordinal.at(i)));
        label(line + 1, tr("%1 keyword range").arg(ordinal.at(i)));
        row.key = new QComboBox;
        row.key->setObjectName(QString("sortKey%1").arg(n));
        row.key->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        row.key->setMinimumContentsLength(8);
        row.key->setStyleSheet("QComboBox {background:#e4f5f5; color:#122f36;}");
        row.order = new QComboBox;
        row.order->setObjectName(QString("sortOrder%1").arg(n));
        row.order->addItems({tr("Ascending"), tr("Descending")});
        row.order->setAccessibleName(tr("%1 keyword order").arg(ordinal.at(i)));
        row.from = new QLineEdit;
        row.to = new QLineEdit;
        row.from->setObjectName(QString("sortFrom%1").arg(n));
        row.to->setObjectName(QString("sortTo%1").arg(n));
        row.from->setPlaceholderText(tr("From"));
        row.to->setPlaceholderText(tr("To"));
        row.from->setToolTip(tr("Inclusive lower limit. Leave blank for no lower limit."));
        row.to->setToolTip(tr("Inclusive upper limit. Leave blank for no upper limit."));
        auto *clear = new QToolButton;
        clear->setText(QString::fromUtf8("×"));
        clear->setObjectName(QString("clearKey%1").arg(n));
        clear->setToolTip(tr("Clear %1 keyword and range").arg(ordinal.at(i).toLower()));
        clear->setStyleSheet("QToolButton { color:#b43131; font-weight:bold; }"
                             "QToolButton:disabled { color:#a5aaad; }");
        grid->addWidget(row.key, line, 1, 1, 2);
        grid->addWidget(row.order, line, 3);
        auto *range = new QHBoxLayout;
        range->setSpacing(4);
        range->addWidget(row.from);
        range->addWidget(row.to);
        range->addWidget(clear);
        grid->addLayout(range, line + 1, 1, 1, 3);
        auto *box = row.key;
        connect(clear, &QToolButton::clicked, box, [box]() {
            box->setCurrentIndex(0);
        });
        connect(row.key, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this, i, code, clear](int index) {
            auto &r = sortRows[i];
            r.from->clear();
            r.to->clear();
            r.order->setCurrentIndex(0);
            r.from->setEnabled(index > 0);
            r.to->setEnabled(index > 0);
            clear->setEnabled(index > 0);
            r.order->setEnabled(index > 0);
            code->setStyleSheet(index > 0 ? "background:#36cf79; color:#092819;"
                                         : "background:#e1f3f3; color:#25353b;");
            r.key->setToolTip(r.key->currentData(Qt::ToolTipRole).toString());
        });
    }
    const int bottom = 2 * TraceSortKey::MaxKeys + 1;
    auto *hint = new QLabel(tr("Double-click a header to add it.\nLeave both limits blank for all values."));
    grid->addWidget(hint, bottom, 0, 1, 3);
    auto *reset = new QPushButton(tr("Clear all"));
    reset->setObjectName("clearSortKeys");
    reset->setAutoDefault(false);
    grid->addWidget(reset, bottom, 3);
    grid->setRowStretch(bottom + 1, 1);
    connect(reset, &QPushButton::clicked, this, [this]() {
        for (auto &row : sortRows)
            row.key->setCurrentIndex(0);
        ui->edMess->clear();
    });
    ui->ckRev->setToolTip(tr("Reverse the complete output order, including ties."));
}

bool SaveAsDialog::readSortKeys(QVector<TraceSortKey> &keys)
{
    for (int i = 0; i < TraceSortKey::MaxKeys; ++i) {
        const auto &row = sortRows[i];
        if (row.key->currentIndex() <= 0)
            continue;
        TraceSortKey key;
        key.header = row.key->currentData().toInt();
        for (const auto &other : keys) {
            if (other.header == key.header) {
                ui->edMess->setText(tr("Keyword %1 duplicates %2.").arg(i + 1).arg(row.key->currentText()));
                row.key->setFocus();
                return false;
            }
        }
        for (auto *edit : {row.from, row.to}) {
            if (edit->text().trimmed().isEmpty())
                continue;
            bool ok = false;
            double value = edit->text().toDouble(&ok);
            if (!ok || !std::isfinite(value)) {
                ui->edMess->setText(tr("Enter a numeric limit for %1.").arg(row.key->currentText()));
                edit->setFocus();
                edit->selectAll();
                return false;
            }
            (edit == row.from ? key.from : key.to) = value;
        }
        if (key.from > key.to) {
            ui->edMess->setText(tr("%1: From must be ≤ To. Use Order for descending sort.").arg(row.key->currentText()));
            row.from->setFocus();
            return false;
        }
        key.descending = row.order->currentIndex() == 1;
        keys.append(key);
    }
    if (keys.isEmpty()) {
        ui->edMess->setText(tr("Choose at least one trace header."));
        sortRows[0].key->setFocus();
        return false;
    }
    return true;
}

void SaveAsDialog::setRunning(bool active)
{
    running = active;
    ui->groupBox_3->setEnabled(!active);
    ui->groupBox_4->setEnabled(!active);
    ui->groupBox_5->setEnabled(!active);
    ui->hdrBox->setEnabled(!active);
    ui->btnClose->setEnabled(!active);
    ui->btnSave->setEnabled(true);
    ui->btnSave->setText(active ? tr("Stop") : tr("Save"));
    ui->btnSave->setIcon(QIcon(active ? ":/images/stop.png" : ":/images/FileSave.png"));
}

void SaveAsDialog::reject()
{
    if (!running)
        QDialog::reject();
    else if (!stopping)
        on_btnSave_clicked();
}

void SaveAsDialog::on_btnSave_clicked()
{
    if (running) {
        stopping = true;
        ui->btnSave->setEnabled(false);
        ui->edMess->setText(tr("Stopping…"));
        emit stop();
        return;
    }

    if (!sf || !sf->Active())
        return;

    ShowProgress("", -1);
    const bool sorting = ui->tabNumExp->currentWidget() == ui->tabHeaders;
    QVector<TraceSortKey> keys;
    int trmin = 0, trmax = sf->Nt(), trstp = 0;
    QString selh = sf->THdef(0)->name;
    if (sorting) {
        if (!readSortKeys(keys))
            return;
    } else if (!ui->ckTrAll->isChecked()) {
        bool ok = true;
        selh = ui->edIdx->text();
        trmin = ReadTxt(ui->edTrMin, ok);
        trmax = ReadTxt(ui->edTrMax, ok);
        trstp = ReadTxt(ui->edTrStp, ok);
        if (!ok || trmin > trmax || trstp < 0 ||
            (sf->ThIdx(selh) == 0 && (trmin < 1 || trmax > sf->Nt()))) {
            ui->edMess->setText(tr("Invalid trace range or step."));
            return;
        }
        if (sf->ThIdx(selh) == 0)
            --trmin;
    }
    int firstSample = 0, endSample = sf->Ns();
    if (!ui->ckTmAll->isChecked()) {
        bool ok1, ok2;
        const double lo = ui->edTmMin->text().toDouble(&ok1);
        const double hi = ui->edTmMax->text().toDouble(&ok2);
        const double dt = sf->Si() * 1000;
        if (!ok1 || !ok2 || !std::isfinite(lo) || !std::isfinite(hi) ||
            dt <= 0 || lo < 0 || lo > hi || hi > sf->Tmax() * 1000 + 1e-7) {
            ui->edMess->setText(tr("Invalid time window (ms)."));
            return;
        }
        firstSample = int(std::ceil(lo / dt - 1e-8));
        endSample = int(std::floor(hi / dt + 1e-8)) + 1;
        if (endSample <= firstSample) {
            ui->edMess->setText(tr("The time window contains no samples."));
            return;
        }
    }
    const int frmt = ui->cbFormat->currentIndex() == 0 ? 5 : 1;

    const QFileInfo sourceFile(
        QString::fromLocal8Bit(sf->Fname().c_str()));
    QString defaultFileName = sourceFile.completeBaseName() + (sorting ? "-sorted" : "-copy");
    if (sorting)
        defaultFileName += ".sgy";
    else if (!sourceFile.suffix().isEmpty())
        defaultFileName += "." + sourceFile.suffix();

    QString fileName = QFileDialog::getSaveFileName(
        this, "Save File As", QDir(curDir).absoluteFilePath(defaultFileName),
        "SEG-Y File (*.sgy *.segy)");
    if (fileName == "") {
        return;
    }

    bool rev = ui->ckRev->isChecked();
    bool isProc = ui->ckProc->isChecked();

    QFileInfo fi(fileName);
    *savDir = fi.dir().absolutePath();

    savedCount = 0;
    stopping = false;
    setRunning(true);

    QThread *thread = new QThread;

    SaveAsWorker *worker =
        new SaveAsWorker(sf, fileName, selh, trmin, trmax, trstp,
                         firstSample, endSample, frmt, rev, isProc, keys);

    worker->moveToThread(thread);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
    connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
    connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
    connect(worker, SIGNAL(eprogr(int, QString)), this,
            SLOT(x_progr(int, QString)));
    connect(worker, &SaveAsWorker::saved, this, [this](int count) { savedCount = count; });
    connect(worker, SIGNAL(efin(QString)), this, SLOT(x_fin(QString)));

    connect(this, SIGNAL(stop()), worker, SLOT(stop()), Qt::DirectConnection);

    thread->start();
}

void SaveAsDialog::ShowProgress(QString mes, int pers)
{
    ui->progressBar->setValue(qMax(0, pers));
    ui->edMess->setText(mes);
}

void SaveAsDialog::x_fin(QString mess)
{
    setRunning(false);
    if (mess.isEmpty()) {
        ShowProgress(savedCount ? tr("Saved %1 traces.").arg(savedCount) : tr("Save cancelled."),
                     savedCount ? 100 : -1);
        return;
    }
    ShowProgress(mess, -1);
    Toast *toast = new Toast(this);
    toast->setDuration(6000);
    toast->setTitle(tr("Save As failed"));
    toast->setText(mess);
    toast->setMaximumWidth(qMax(300, width() / 2));
    toast->applyPreset(ToastPreset::ERROR_NOTIFICATION);
    toast->show();
}

void SaveAsDialog::x_progr(int pers, QString mess)
{
    if (!stopping)
        ShowProgress(mess, pers);
}

void SaveAsDialog::on_btnClose_clicked()
{
    close();
}

void SaveAsDialog::FillHdrListGrid()
{
    const int l = sf->ThCount();
    hdrListGrid.setRowCount(l);
    for (int n = 0; n < l; n++) {
        TrHdrDef *h = sf->THdef(n);
        hdrListGrid.setCell(n, 0, h->name);
        hdrListGrid.setCell(n, 1, h->desc);
    }
    for (auto &row : sortRows) {
        auto *box = row.key;
        const QString previous = box->currentText();
        {
            const QSignalBlocker block(box);
            box->clear();
            box->addItem(tr("Null"), -1);
            for (int i = 0; i < l; ++i) {
                auto *h = sf->THdef(i);
                if (h->frmt < 0 || !h->expr.ExprString().isEmpty())
                    continue;
                box->addItem(h->name, i);
                const QString tip = h->frmt == 0 ? h->desc :
                    tr("%1\nBytes %2–%3, %4").arg(h->desc).arg(h->pos)
                        .arg(h->pos + h->frmt % 10 - 1).arg(FormatList::name(h->frmt));
                box->setItemData(box->count() - 1, tip, Qt::ToolTipRole);
            }
            box->setCurrentIndex(box->findText(previous));
        }
        if (box->currentIndex() < 0)
            box->setCurrentIndex(0);
    }
}

void SaveAsDialog::FillLimits()
{
    int tm1 = sf->Tmin() * 1000;
    double tm2 = sf->Tmax() * 1000;

    int tr1 = 1;
    int tr2 = sf->Nt();

    if (ui->edIdx->text() == "") {
        ui->edIdx->setText(hdrListGrid.Cell(0, 0));
    }

    if (ui->ckTmAll->isChecked()) {
        ui->edTmMin->setText(QString::number(tm1));
        ui->edTmMax->setText(QString::number(tm2, 'g', 12));
        ui->edTmMin->setEnabled(false);
        ui->edTmMax->setEnabled(false);
        ui->btnTmMax->setEnabled(false);
        ui->btnTmMin->setEnabled(false);
    } else {
        ui->edTmMin->setEnabled(true);
        ui->edTmMax->setEnabled(true);
        ui->btnTmMax->setEnabled(true);
        ui->btnTmMin->setEnabled(true);
    }

    if (ui->ckTrAll->isChecked()) {
        ui->edTrMin->setText(QString::number(tr1));
        ui->edTrMax->setText(QString::number(tr2));
        ui->edTrStp->setText("0");
        ui->edTrMin->setEnabled(false);
        ui->edTrMax->setEnabled(false);
        ui->edTrStp->setEnabled(false);
        ui->btnTrMin->setEnabled(false);
        ui->btnTrMax->setEnabled(false);
        ui->btnTrStp->setEnabled(false);
    } else {
        ui->edTrMin->setEnabled(true);
        ui->edTrMax->setEnabled(true);
        ui->edTrStp->setEnabled(true);
        ui->btnTrMin->setEnabled(true);
        ui->btnTrMax->setEnabled(true);
        ui->btnTrStp->setEnabled(true);
    }
}

int SaveAsDialog::ReadTxt(QLineEdit *edt, bool &ok)
{
    bool Ok;
    int v = edt->text().toInt(&Ok);

    ok = ok && Ok;
    QPalette colors = palette();
    if (!Ok)
        colors.setColor(QPalette::Text, Qt::red);
    edt->setPalette(colors);

    return v;
}

void SaveAsDialog::show()
{
    const QString source = QString::fromLocal8Bit(sf->Fname().c_str());
    sourceName->setText(QFileInfo(source).fileName());
    sourceName->setToolTip(source);
    sourceName->setCursorPosition(0);
    if (source != lastSource) {
        for (auto &row : sortRows)
            row.key->setCurrentIndex(0);
        lastSource = source;
    }
    FillHdrListGrid();
    FillLimits();
    ShowProgress("", -1);
    if (auto *screen = QGuiApplication::screenAt(QCursor::pos()))
        resize(width(), qMin(752, screen->availableGeometry().height() - 48));
    QDialog::show();
}

void SaveAsDialog::hdrListEvent(int row, int mode)
{
    if (running || row < 0 || row >= sf->ThCount())
        return;
    if (mode == 2 && ui->tabNumExp->currentWidget() == ui->tabHeaders) {
        SortRow *empty = nullptr;
        for (auto &r : sortRows) {
            if (r.key->currentData().toInt() == row) {
                r.from->setFocus();
                return;
            }
            if (!empty && r.key->currentIndex() == 0)
                empty = &r;
        }
        if (!empty) {
            ui->edMess->setText(tr("All five keywords are in use. Change one in its dropdown."));
            return;
        }
        const int index = empty->key->findData(row);
        if (index < 0) {
            ui->edMess->setText(tr("Choose a stored header field or Trace."));
            return;
        }
        empty->key->setCurrentIndex(index);
        empty->from->setFocus();
        ui->edMess->clear();
        return;
    }
    if (mode == 1) {
        if (ui->tabNumExp->currentIndex() == 0) {
            ui->edIdx->setText(hdrListGrid.Cell(row, 0));
        }
    }
}

void SaveAsDialog::on_ckTrAll_clicked()
{
    FillLimits();
}

void SaveAsDialog::on_ckTmAll_clicked()
{
    FillLimits();
}

void SaveAsDialog::on_btnTrMin_clicked()
{
    ui->edTrMin->setText("1");
}

void SaveAsDialog::on_btnTrMax_clicked()
{
    int tr2 = sf->Nt();
    ui->edTrMax->setText(QString::number(tr2));
}

void SaveAsDialog::on_btnTrStp_clicked()
{
    ui->edTrStp->setText("0");
}

void SaveAsDialog::on_btnTmMin_clicked()
{
    int tm1 = sf->Tmin() * 1000;
    ui->edTmMin->setText(QString::number(tm1));
}

void SaveAsDialog::on_btnTmMax_clicked()
{
    ui->edTmMax->setText(QString::number(sf->Tmax() * 1000, 'g', 12));
}
