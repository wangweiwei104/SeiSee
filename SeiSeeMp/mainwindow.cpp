#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QClipboard>

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPen>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTabBar>
#include <QTextCodec>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include "Toast.h"
#include "customcontrols.h"
#include "exportdpimenustyle.h"

#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "gfxobj.h"
#include "gfxstyle.h"
#include "gfxsrcseismemsegd.h"
#include "sgyfile.h"

#include "seistrexpr.h"

#include "furlib.h"
#include "util2.h"
#include "util2qt.h"

namespace {

QString uniqueScreenshotPath(const QString &directory, const QString &name)
{
    const QDir output(directory);
    const QFileInfo info(name);
    QString path = output.filePath(name);
    for (int number = 1; QFileInfo::exists(path) || QFileInfo(path).isSymLink(); ++number) {
        path = output.filePath(QString("%1_%2.%3")
                                   .arg(info.completeBaseName()).arg(number)
                                   .arg(info.suffix()));
    }
    return path;
}

void showScreenshotToast(QWidget *parent, const QString &title,
                         const QString &text, ToastPreset preset)
{
    Toast *toast = new Toast(parent);
    toast->setDuration(5000);
    toast->setTitle(title);
    toast->setText(text);
    toast->setBorderRadius(10);
    toast->setMaximumWidth(qMax(250, parent->width() / 2));
    toast->applyPreset(preset);
    toast->show();
}

} // namespace

#ifdef _MSC_VER
// #include <vld.h>
#pragma warning(push)
#pragma warning(disable : 4267 4100 4068)
#endif

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , colorMapMode(false)
{

#if QT_VERSION < 0x050000
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("utf-8"));
#endif

    qRegisterMetaType<DirList>("DirList");

    busy = false;
    expu_running = false;

    QString dir = QDir::tempPath();
    undofn = dir + "/" + QUuid::createUuid().toString() + ".tmp";

    QStringList paths = QCoreApplication::libraryPaths();
    paths.append(".");
    paths.append("imageformats");
    paths.append("platforms");
    paths.append("sqldrivers");
    QCoreApplication::setLibraryPaths(paths);

    ui->setupUi(this);
    ui->captureBtn->setToolTip(tr("Capture screenshot"));
    ui->goBackBtn->setEnabled(false);
    const auto setWhiteBackground = [](QWidget *widget) {
        widget->setAutoFillBackground(true);
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window, Qt::white);
        palette.setColor(QPalette::Base, Qt::white);
        widget->setPalette(palette);
    };
    setWhiteBackground(ui->seisFrame1);
    setWhiteBackground(ui->seisFrame);

    // QAction::data is not a Qt property: Designer setProperty("data") does
    // not populate the value read by the DPI menu handler.
    ui->actionExportDpi300->setData(300);
    ui->actionExportDpi400->setData(400);
    ui->actionExportDpi600->setData(600);
    qApp->setStyleSheet(
        QStringLiteral(
            // 1. 原有按钮样式
            "QPushButton, QToolButton { border: 2px solid transparent; "
            "border-radius: %1px; } "
            "QPushButton:hover, QToolButton:hover { "
            "background-color: %2; } "
            "QPushButton:pressed, QToolButton:pressed { "
            "background-color: %3; } "
            
            // 2. 原有 GroupBox 和 CustomFrame 样式
            "QGroupBox { border: 1px solid #D3D3D3; "
            "border-radius: 6px; padding-top: 18px; "
            "padding-left: 2px; padding-right: 2px; "
            "padding-bottom: 2px; } "
            "CustomFrame { border: 1px solid #D3D3D3; "
            "border-radius: 6px; padding: 2px; } "
            "QGroupBox::title { subcontrol-origin: border; "
            "subcontrol-position: top left; left: 8px; top: 5px; } "
            "QMenuBar { background-color: palette(window); } "

            // 3. 新增：QTabWidget 样式
            "QTabBar { qproperty-drawBase: 0; } "
            "QTabWidget::pane { border: none; } "
            "QTabBar::tab { background-color: transparent; "
            "color: palette(windowText); border-bottom: 2px solid transparent; "
            "padding: 2px 4px; margin-right: 12px; } "
            "QTabBar::tab:hover:!selected { "
            "border-bottom: 2px solid palette(mid); } "
            "QTabBar::tab:selected { color: #1c6dd1; "
            "border-bottom: 2px solid #1c6dd1;} "
        )
        .arg(GfxStyle::ButtonCornerRadius)
        .arg(QString::fromLatin1(GfxStyle::ButtonHoverBackground))
        .arg(QString::fromLatin1(GfxStyle::ButtonPressedBackground))
        + scrollBarStyleSheet() + QStringLiteral(" ") + sliderStyleSheet()
    );

    QSettings settings("WW", "SeiSeeMp");
    m_recentDirectories = settings.value("RecentDirectories").toStringList();

    ui->clearTraceHighlightBtn->setToolTip(
        tr("Clear selected trace highlight"));
    ui->exportHiResBtn->setToolTip(tr("Export high-resolution image"));

    ui->menu_File->setStyle(new ExportDpiMenuStyle(this));
    ui->menu_Recent_Folders->setStyle(new ExportDpiMenuStyle(this));
    ui->menuView->setStyle(new ExportDpiMenuStyle(this));
    ui->menu_Export_DPI->setStyle(new ExportDpiMenuStyle(this));
    ui->dirGroup->setMinimumWidth(130);
    ui->dirGroup->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    ui->HdrBox->setMinimumWidth(130);
    ui->HdrBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    ui->splitter->setSizes({240, 240, 650});
    ui->splitter_2->setSizes({200, 450});
    ui->splitter_3->setSizes({200, 450});
    ui->SeisTab->setMinimumWidth(0);
    ui->SeisTab->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    ui->frame_2->setMinimumWidth(0);
    ui->HeBox->setMinimumWidth(0);
    ui->frame_6->setMinimumWidth(0);

    const QList<QSlider *> scaleSliders = {
        ui->TrSlider, ui->TmSlider, ui->GnSlider
    };
    for (QSlider *slider : scaleSliders) {
        slider->setMinimumWidth(0);
        slider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    ui->gridLayout->setColumnStretch(1, 1);

    const int numericEditWidth =
        QFontMetrics(ui->edTr->font()).horizontalAdvance(
            QStringLiteral("-123.4567")) +
        8;
    const QList<QLineEdit *> scaleEdits = {
        ui->edTr, ui->edTm, ui->edGn
    };
    for (QLineEdit *edit : scaleEdits)
        edit->setMinimumWidth(numericEditWidth);
    ui->groupBox_3->setMinimumWidth(
        ui->groupBox_3->minimumSizeHint().width());

    for (QWidget *optionalGroup :
         {ui->groupBox_2, ui->groupBox_13, ui->groupBox_15}) {
        optionalGroup->setMinimumWidth(0);
    }
    connect(ui->splitter, &QSplitter::splitterMoved, this,
            [this](int, int) {
                QTimer::singleShot(
                    0, this, [this]() { updateCompactSeismicControls(); });
            });

    QBoxLayout *zoomLayout =
        qobject_cast<QBoxLayout *>(ui->zoomAllBtn->parentWidget()->layout());
    if (zoomLayout) {
        const QList<QPushButton *> zoomButtons = {
            ui->zoomAllBtn, ui->zoomInBtn, ui->zoomOutBtn,
            ui->zoomWinBtn, ui->zoomPreBtn
        };
        for (QPushButton *button : zoomButtons)
            zoomLayout->removeWidget(button);
        for (int index = 0; index < zoomButtons.size(); ++index)
            zoomLayout->insertWidget(index, zoomButtons[index]);
    }

    setWindowIcon(QApplication::windowIcon());
    connect(ui->SeisTab, &QTabWidget::currentChanged, this,
            [this](int index) {
                if (index != ui->SeisTab->indexOf(ui->HdrsPg))
                    return;

                QTimer::singleShot(0, this, [this]() {
                    if (!ui || !ui->seisFrame->isVisible())
                        return;

                    seisView.refreshScreenDpi();
                    hdrsView.refreshScreenDpi();
                    hdrsBottomView.refreshScreenDpi();
                    timeView.refreshScreenDpi();
                    timeRightView.refreshScreenDpi();
                    hlabView.refreshScreenDpi();
                    seisSct.Preset();
                    if (ui->HdrsPg->layout())
                        ui->HdrsPg->layout()->activate();
                    if (ui->seisFrame->layout())
                        ui->seisFrame->layout()->activate();
                    updateCompactSeismicControls();
                    ArrangeSections();
                    // seisView.update();
                    // hdrsView.update();
                    // hdrsBottomView.update();
                    // timeView.update();
                    // timeRightView.update();
                    // hlabView.update();
                });
            });

    QTimer::singleShot(0, this,
                       [this]() { updateCompactSeismicControls(); });
    QFont directoryGridFont = QApplication::font();
    directoryGridFont.setPointSizeF(GfxStyle::DirectoryGridFontPointSize);
    ui->dirFrame->setFont(directoryGridFont);

    eExpIdx = 0;

    statusBar()->setContentsMargins(6, 0, 6, 2);

    m_statMess = new QLabel("SeiSeeMp", this);
    m_statMess->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    m_statTrcn = new QLabel("Trace ", this);
    m_statTrcn->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    m_statTime = new QLabel("Time=", this);
    m_statTime->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    //  m_statAmp  = new QLabel("Amp=", this);
    m_statAmp = new QLabel("", this);
    m_statAmp->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    //  m_statFfid  = new QLabel("FFID=", this);
    m_statFfid = new QLabel("", this);
    m_statFfid->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    //  m_statSp = new QLabel("SP=", this);
    m_statSp = new QLabel("", this);
    m_statSp->setFrameStyle(QFrame::Panel | QFrame::Sunken);

    m_statusRight = new QLabel(VERSION, this);
    m_statusRight->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    m_exportStatus = new QLabel("", this);
    m_exportStatus->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    const auto setStatusWidgetSizing = [](QWidget *widget) {
        widget->setMinimumWidth(0);
        widget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    };
    setStatusWidgetSizing(m_statMess);
    setStatusWidgetSizing(m_statTrcn);
    setStatusWidgetSizing(m_statTime);
    setStatusWidgetSizing(m_statAmp);
    setStatusWidgetSizing(m_statFfid);
    setStatusWidgetSizing(m_statSp);
    setStatusWidgetSizing(m_statusRight);
    setStatusWidgetSizing(m_exportStatus);
    statusBar()->addPermanentWidget(m_statMess, 1);
    statusBar()->addPermanentWidget(m_statTrcn, 1);
    statusBar()->addPermanentWidget(m_statTime, 1);
    statusBar()->addPermanentWidget(m_statAmp, 1);
    statusBar()->addPermanentWidget(m_statFfid, 1);
    statusBar()->addPermanentWidget(m_statSp, 1);
    statusBar()->addPermanentWidget(m_statusRight, 1);
    statusBar()->addPermanentWidget(m_exportStatus, 1);

    progressBar = new QProgressBar;
    progressBar->setAlignment(Qt::AlignCenter);
    progressBar->setTextVisible(true);
    progressBar->setFormat("xxxx%p%");
    progressBar->setTextVisible(false);
    setStatusWidgetSizing(progressBar);
    statusBar()->addPermanentWidget(progressBar, 1);

    progressBar->setValue(0);
    progressBar->setMinimum(0);
    progressBar->setMaximum(100);

    chsSel.resize(1000);
    chsSel.fill(false);

    _f1 = 10;
    _f2 = 20;
    _f3 = 500;
    _f4 = 1000;

    _agcw = 1000;
    _agcType = 0;

    _dly_min = 0;
    _dly_max = 0;

    //----------------------------------------------------------
    const auto setHorizontalOnlyTableLines = [](MyStringTable *table) {
        table->setShowGrid(false);
        table->setStyleSheet(QStringLiteral(
            "QTableView { border: none; border-top: 1px solid #C0C0C0;"
            // "border-bottom: 1px solid #C0C0C0;"
            "selection-background-color: %1; selection-color: %2; }"
            "QTableView::item { border: none;"
            "border-bottom: 1px solid #DCDCDC; }"
            "QTableView::item:selected { background-color: %1; color: %2; }"
            "QHeaderView::section { background-color: #F5F5F5; padding: 4px;"
            "border: none; border-bottom: 1px solid #C0C0C0; }")
            .arg(QStringLiteral("#1c6dd1"), QStringLiteral("#ffffff")));
    };

    dirGrid.setRowCount(0);
    dirGrid.setColCount(2);
    dirGrid.setIconSize(QSize(16, 16));
    dirGrid.verticalHeader()->setVisible(false);
    setHorizontalOnlyTableLines(&dirGrid);

    dirGrid.setColLabel(0, "Name");
    dirGrid.setColLabel(1, "Type");
    dirGrid.setColWidthInCharacters(
        1, GfxStyle::DirectoryTypeCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    dirGrid.setColWidthToStretch(
        0, GfxStyle::TableColumnHorizontalPadding);
    // 增加鼠标滑过文件名的tips
    dirGrid.setMouseTracking(true);
    dirGrid.viewport()->setMouseTracking(true);
    dirGrid.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&dirGrid, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &position) {
                showFileContextMenu(&dirGrid, position, false);
            });

    QVBoxLayout *dirGridLayout = new QVBoxLayout;
    dirGridLayout->setMargin(GfxStyle::CompactLayoutMargin);
    dirGridLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    dirGridLayout->addWidget(&dirGrid);
    ui->dirFrame->setLayout(dirGridLayout);

    comparisonGrid.setRowCount(0);
    comparisonGrid.setColCount(3);
    comparisonGrid.setIconSize(QSize(16, 16));
    comparisonGrid.verticalHeader()->setVisible(false);
    setHorizontalOnlyTableLines(&comparisonGrid);
    comparisonGrid.setColLabel(0, "Key");
    comparisonGrid.setColLabel(1, "Name");
    comparisonGrid.setColLabel(2, "Type");
    comparisonGrid.setColWidthInCharacters(
        0, GfxStyle::CompareKeyCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    comparisonGrid.setColWidthInCharacters(
        2, GfxStyle::DirectoryTypeCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    comparisonGrid.setColWidthToStretch(
        1, GfxStyle::TableColumnHorizontalPadding);
    comparisonGrid.setContextMenuPolicy(Qt::CustomContextMenu);
    comparisonGrid.setMinimumHeight(75);
    connect(&comparisonGrid, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &position) {
                showFileContextMenu(&comparisonGrid, position, true);
            });
    connect(&comparisonGrid, &MyStringTable::rowEvent, this,
            [this](int row, int mode) {
                if (mode == 1 || mode == 2)
                    openComparisonFile(row);
            });

    comparisonGroup = new QGroupBox(tr("Compare"));
    QVBoxLayout *comparisonLayout = new QVBoxLayout(comparisonGroup);
    comparisonLayout->setContentsMargins(
        GfxStyle::CompactLayoutMargin, GfxStyle::CompactLayoutMargin,
        GfxStyle::CompactLayoutMargin, GfxStyle::CompactLayoutMargin);
    comparisonLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    QPushButton *removeAllComparisonButton =
        new QPushButton(comparisonGroup);
    removeAllComparisonButton->setIcon(QIcon(":/images/RemoveALL.png"));
    removeAllComparisonButton->setText(QString());
    removeAllComparisonButton->setToolTip(tr("Remove all"));
    removeAllComparisonButton->setFixedSize(
        GfxStyle::StandardIconButtonSize, GfxStyle::StandardIconButtonSize);
    removeAllComparisonButton->setIconSize(
        QSize(GfxStyle::StandardIconSize, GfxStyle::StandardIconSize));
    removeAllComparisonButton->setSizePolicy(
        QSizePolicy::Fixed, QSizePolicy::Fixed);
    comparisonLayout->addWidget(removeAllComparisonButton, 0, Qt::AlignLeft);
    comparisonLayout->addWidget(&comparisonGrid);
    connect(removeAllComparisonButton, &QPushButton::clicked, this, [this]() {
        comparisonFiles.clear();
        refreshComparisonGrid();
    });
    comparisonGroup->setMinimumHeight(105);
    comparisonGroup->setMinimumWidth(130);
    comparisonGroup->setSizePolicy(QSizePolicy::Ignored,
                                   QSizePolicy::Preferred);
    comparisonGroup->hide();
    comparisonSplitter = new QSplitter(Qt::Vertical);
    comparisonSplitter->setObjectName(
        QStringLiteral("directoryCompareSplitter"));
    comparisonSplitter->setHandleWidth(5);
    comparisonSplitter->setChildrenCollapsible(false);
    comparisonSplitter->addWidget(ui->dirGroup);
    comparisonSplitter->addWidget(comparisonGroup);
    comparisonSplitter->setStretchFactor(0, 2);
    comparisonSplitter->setStretchFactor(1, 1);
    ui->splitter->insertWidget(0, comparisonSplitter);

    //----------------------------------------------------------
    binHdrGrid.setRowCount(0);
    binHdrGrid.setColCount(3);
    binHdrGrid.verticalHeader()->setVisible(false);
    binHdrGrid.setColLabel(0, "Value");
    binHdrGrid.setColLabel(1, "Description");
    binHdrGrid.setColLabel(2, "Bytes");
    binHdrGrid.setColWidthInCharacters(
        0, GfxStyle::BinaryHeaderValueCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    binHdrGrid.setColWidthToContents(
        1, GfxStyle::TableColumnHorizontalPadding);
    binHdrGrid.setColWidthInCharacters(
        2, GfxStyle::HeaderBytesCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);

    QVBoxLayout *binHdrLayout = new QVBoxLayout;
    binHdrLayout->setMargin(GfxStyle::CompactLayoutMargin);
    binHdrLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    binHdrLayout->addWidget(&binHdrGrid);
    ui->binHdrFrame->setLayout(binHdrLayout);

    //----------------------------------------------------------
    trcHdrGrid.setRowCount(0);
    trcHdrGrid.setColCount(4);
    trcHdrGrid.verticalHeader()->setVisible(false);
    trcHdrGrid.setColLabel(0, "Value");
    trcHdrGrid.setColLabel(1, "Bytes");
    trcHdrGrid.setColLabel(2, "Name");
    trcHdrGrid.setColLabel(3, "Description");
    trcHdrGrid.setColWidthInCharacters(
        0, GfxStyle::TraceHeaderValueCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    trcHdrGrid.setColWidthInCharacters(
        1, GfxStyle::HeaderBytesCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    trcHdrGrid.setColWidthInCharacters(
        2, GfxStyle::HeaderNameCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    trcHdrGrid.setColWidthToStretch(
        3, GfxStyle::TableColumnHorizontalPadding);

    QVBoxLayout *trcHdrLayout = new QVBoxLayout;
    trcHdrLayout->setMargin(GfxStyle::CompactLayoutMargin);
    trcHdrLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    trcHdrLayout->addWidget(&trcHdrGrid);
    ui->trcHdrFrame->setLayout(trcHdrLayout);

    //----------------------------------------------------------
    trcDatGrid.setRowCount(0);
    trcDatGrid.setColCount(3);
    trcDatGrid.verticalHeader()->setVisible(false);
    trcDatGrid.setColLabel(0, "Index");
    trcDatGrid.setColLabel(1, "Time");
    trcDatGrid.setColLabel(2, "Sample");
    trcDatGrid.setColWidthInCharacters(
        0, GfxStyle::TraceDataIndexCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    trcDatGrid.setColWidthInCharacters(
        1, GfxStyle::TraceDataTimeCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    trcDatGrid.setColWidthToStretch(
        2, GfxStyle::TableColumnHorizontalPadding);

    QVBoxLayout *trcDatLayout = new QVBoxLayout;
    trcDatLayout->setMargin(GfxStyle::CompactLayoutMargin);
    trcDatLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    trcDatLayout->addWidget(&trcDatGrid);
    ui->trcDatFrame->setLayout(trcDatLayout);

    //----------------------------------------------------------
    hdrListCkGrid.setRowCount(0);
    hdrListCkGrid.setColCount(4);
    hdrListCkGrid.verticalHeader()->setVisible(false);
    hdrListCkGrid.setColLabel(0, "");
    hdrListCkGrid.setColLabel(1, "Bytes");
    hdrListCkGrid.setColLabel(2, "Name");
    hdrListCkGrid.setColLabel(3, "Description");
    hdrListCkGrid.setColWidthToCheckIndicator(
        0, GfxStyle::TableColumnHorizontalPadding +
               GfxStyle::CheckIndicatorColumnExtraPadding);
    hdrListCkGrid.setColWidthInCharacters(
        1, GfxStyle::HeaderBytesCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    hdrListCkGrid.setColWidthInCharacters(
        2, GfxStyle::HeaderNameCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    hdrListCkGrid.setColWidthToContents(
        3, GfxStyle::TableColumnHorizontalPadding);
    hdrListCkGrid.setColChkbx(0, true);

    QVBoxLayout *hdrListCkLayout = new QVBoxLayout;
    hdrListCkLayout->setMargin(GfxStyle::CompactLayoutMargin);
    hdrListCkLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    hdrListCkLayout->addWidget(&hdrListCkGrid);
    ui->hdrListCkFrame->setLayout(hdrListCkLayout);

    hdrElstCkGrid.setRowCount(0);
    hdrElstCkGrid.setColCount(4);
    hdrElstCkGrid.verticalHeader()->setVisible(false);
    hdrElstCkGrid.setColLabel(0, "");
    hdrElstCkGrid.setColLabel(1, "Bytes");
    hdrElstCkGrid.setColLabel(2, "Name");
    hdrElstCkGrid.setColLabel(3, "Description");
    hdrElstCkGrid.setColWidthToCheckIndicator(
        0, GfxStyle::TableColumnHorizontalPadding +
               GfxStyle::CheckIndicatorColumnExtraPadding);
    hdrElstCkGrid.setColWidthInCharacters(
        1, GfxStyle::HeaderBytesCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    hdrElstCkGrid.setColWidthInCharacters(
        2, GfxStyle::HeaderNameCharacterCount,
        GfxStyle::TableColumnHorizontalPadding);
    hdrElstCkGrid.setColWidthToContents(
        3, GfxStyle::TableColumnHorizontalPadding);
    hdrElstCkGrid.setColChkbx(0, true);

    QVBoxLayout *hdrElstCkLayout = new QVBoxLayout;
    hdrElstCkLayout->setMargin(GfxStyle::CompactLayoutMargin);
    hdrElstCkLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    hdrElstCkLayout->addWidget(&hdrElstCkGrid);
    ui->hdrElstCkFrame->setLayout(hdrElstCkLayout);

    //----------------------------------------------------------

    hdrListDtGrid.setRowCount(0);
    hdrListDtGrid.setColCount(1);
    hdrListDtGrid.setColLabel(0, "Trace");
    hdrListDtGrid.setColWidthInCharacters(
        0, GfxStyle::TraceHeaderValueCharacterCount);

    QVBoxLayout *hdrListDtLayout = new QVBoxLayout;
    hdrListDtLayout->setMargin(GfxStyle::CompactLayoutMargin);
    hdrListDtLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    hdrListDtLayout->addWidget(&hdrListDtGrid);
    ui->hdrListDtFrame->setLayout(hdrListDtLayout);

    hdrElstDtGrid.setRowCount(0);
    hdrElstDtGrid.setColCount(1);
    hdrElstDtGrid.setColLabel(0, "Trace");
    hdrElstDtGrid.setColWidthInCharacters(
        0, GfxStyle::TraceHeaderValueCharacterCount);

    QVBoxLayout *hdrElstDtLayout = new QVBoxLayout;
    hdrElstDtLayout->setMargin(GfxStyle::CompactLayoutMargin);
    hdrElstDtLayout->setSpacing(GfxStyle::CompactLayoutSpacing);
    hdrElstDtLayout->addWidget(&hdrElstDtGrid);
    ui->hdrElstDtFrame->setLayout(hdrElstDtLayout);

    //----------------------------------------------------------

    seisSct.setWFcolor(Qt::black);
    seisSct.setWLcolor(Qt::black);

    seisView.setXs(1);
    seisView.setYs(1);

    timeAxis.setView(&timeView);
    timeRightAxis.setView(&timeRightView);
    hdrsAxis.setView(&hdrsView);
    hdrsBottomAxis.setView(&hdrsBottomView);
    seisSct.setView(&seisView);
    hdrsLab.setView(&hlabView);

    timeRightAxis.setRightSide(true);
    hdrsBottomAxis.setBottomSide(true);
    timeAxis.setTrim(false);
    timeRightAxis.setTrim(false);
    hdrsAxis.setTrim(false);
    hdrsBottomAxis.setTrim(false);
    hdrsLab.setTrim(false);

    seisSct.setSrc(&seisSrc);
    hdrsAxis.setSrc(&seisSrc);
    hdrsBottomAxis.setSrc(&seisSrc);

    timeAxis.setYo(0);
    timeAxis.setXo(0);
    timeAxis.setX1(0);
    timeAxis.setX2(13);
    timeAxis.setY1(0);
    timeAxis.setY2(6);
    timeAxis.setYs(10);
    timeAxis.setTi(0.1);
    timeRightAxis.setYo(0);
    timeRightAxis.setXo(0);
    timeRightAxis.setX1(0);
    timeRightAxis.setX2(13);
    timeRightAxis.setY1(0);
    timeRightAxis.setY2(6);
    timeRightAxis.setYs(10);
    timeRightAxis.setTi(0.1);

    seisSct.setTi(0.1);

    hdrsScrl = new MyScrollArea(&hdrsView, 2);
    hdrsBottomScrl = new MyScrollArea(&hdrsBottomView, 2);
    seisScrl = new MyScrollArea(&seisView, 3);
    timeScrl = new MyScrollArea(&timeView, 1);
    timeRightScrl = new MyScrollArea(&timeRightView, 1);
    horizontalAxisScrollBar = new AxisScrollBar(Qt::Horizontal, this);
    verticalAxisScrollBar = new AxisScrollBar(Qt::Vertical, this);
    horizontalAxisScrollBar->setObjectName("seismicHorizontalScrollBar");
    verticalAxisScrollBar->setObjectName("seismicVerticalScrollBar");

    // 滚动条交汇处没有控件，使用系统窗口背景填充。
    const QColor axisScrollBarTrackColor =
        horizontalAxisScrollBar->palette().color(QPalette::Window);

    auto applySystemPaletteBackground = [](QWidget *widget,
                                           const QColor &color) {
        widget->setAutoFillBackground(true);
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window, color);
        widget->setPalette(palette);
    };

    QWidget *axisScrollBarCorner = new QWidget(ui->seisFrame);
    applySystemPaletteBackground(axisScrollBarCorner, axisScrollBarTrackColor);

    // 超出地震数据显示部分显示白色
    seisScrl->viewport()->setStyleSheet("background-color: white;");

    connect(seisScrl->horizontalScrollBar(), SIGNAL(rangeChanged(int, int)),
            this, SLOT(syncHorizontalAxisScrollBar(int, int)));
    connect(seisScrl->verticalScrollBar(), SIGNAL(rangeChanged(int, int)), this,
            SLOT(syncVerticalAxisScrollBar(int, int)));
    connect(seisScrl->horizontalScrollBar(), SIGNAL(valueChanged(int)),
            horizontalAxisScrollBar, SLOT(setValue(int)));
    connect(horizontalAxisScrollBar, SIGNAL(valueChanged(int)),
            seisScrl->horizontalScrollBar(), SLOT(setValue(int)));
    connect(seisScrl->verticalScrollBar(), SIGNAL(valueChanged(int)),
            verticalAxisScrollBar, SLOT(setValue(int)));
    connect(verticalAxisScrollBar, SIGNAL(valueChanged(int)),
            seisScrl->verticalScrollBar(), SLOT(setValue(int)));

    timeLabel = new GfxTimeLabel(timeScrl->viewport());
    auto arrangeOnDpiChange = [this]() {
        QTimer::singleShot(0, this, [this]() {
            if (ui && ui->seisFrame->isVisible())
                ArrangeSections();
        });
    };
    connect(&timeView, &GfxView::dpiChanged, this, arrangeOnDpiChange);
    connect(&timeRightView, &GfxView::dpiChanged, this, arrangeOnDpiChange);
    connect(&seisView, &GfxView::dpiChanged, this, arrangeOnDpiChange);
    connect(&hdrsView, &GfxView::dpiChanged, this, arrangeOnDpiChange);
    connect(&hdrsBottomView, &GfxView::dpiChanged, this,
            arrangeOnDpiChange);
    connect(&hlabView, &GfxView::dpiChanged, this, arrangeOnDpiChange);
    timeLabel->show();
    timeLabel->raise();

    // 创建 QFont 对象
    QFont monoFont(GfxStyle::TextEditorFontFamily);
    // 使用样式提示让系统自动选择等宽字体
    // monoFont.setStyleHint(QFont::Monospace);
    monoFont.setStyleHint(GfxStyle::TextEditorFontStyleHint);
    monoFont.setPointSizeF(GfxStyle::TextEditorFontPointSize);

    // 应用到 QPlainTextEdit
    ui->InfoTxt->setFont(monoFont);

    ui->TxtHdrEdit->setFont(monoFont);

    myEventCatcher *ef;

    ef = new myEventCatcher(1, this);
    ui->edGn->installEventFilter(ef);

    connect(ef, SIGNAL(whellEvent(int, QWheelEvent *)), this,
            SLOT(edWhellEvent(int, QWheelEvent *)));

    ef = new myEventCatcher(2, this);
    ui->edTm->installEventFilter(ef);

    connect(ef, SIGNAL(whellEvent(int, QWheelEvent *)), this,
            SLOT(edWhellEvent(int, QWheelEvent *)));

    ef = new myEventCatcher(3, this);
    ui->edTr->installEventFilter(ef);

    myTextEditEventCatcher *tf = new myTextEditEventCatcher(1, this);
    ui->TxtHdrEdit->installEventFilter(tf);

    connect(tf, SIGNAL(keyEvent(int, QKeyEvent *)), this,
            SLOT(txtEditKeyEvent(int, QKeyEvent *)));

    connect(ui->TxtHdrEdit, SIGNAL(textChanged()), this,
            SLOT(txtEditChanged()));

    connect(&binHdrGrid, SIGNAL(textChanged()), this,
            SLOT(binHdrGridChangedEvent()));

    connect(ef, SIGNAL(whellEvent(int, QWheelEvent *)), this,
            SLOT(edWhellEvent(int, QWheelEvent *)));

    connect(seisScrl, SIGNAL(mouseEvent(QMouseEvent *)), this,
            SLOT(viewMouseEvent(QMouseEvent *)));

    connect(seisScrl, SIGNAL(zoomW(QRect)), this, SLOT(winZoom(QRect)));

    connect(seisScrl, SIGNAL(zoomChanged(double, double, int, int)), this,
            SLOT(sclZoom(double, double, int, int)));

    connect(timeScrl, SIGNAL(zoomChanged(double, double, int, int)), this,
            SLOT(sclZoomV(double, double, int, int)));

    connect(timeRightScrl, SIGNAL(zoomChanged(double, double, int, int)), this,
            SLOT(sclZoomV(double, double, int, int)));

    connect(hdrsScrl, SIGNAL(zoomChanged(double, double, int, int)), this,
            SLOT(sclZoomH(double, double, int, int)));

    connect(hdrsBottomScrl, SIGNAL(zoomChanged(double, double, int, int)), this,
            SLOT(sclZoomH(double, double, int, int)));

    connect(&dirGrid, SIGNAL(rowEvent(int, int)), this,
            SLOT(dirGridEvent(int, int)));

    connect(&hdrListCkGrid, SIGNAL(rowEvent(int, int)), this,
            SLOT(hdrListCkEvent(int, int)));

    connect(&hdrElstCkGrid, SIGNAL(rowEvent(int, int)), this,
            SLOT(hdrElstCkEvent(int, int)));

    connect(&hdrListDtGrid, SIGNAL(rowEvent(qint64, int)), this,
            SLOT(hdrListDtGridEvent(qint64, int)));

    connect(&hdrListDtGrid, SIGNAL(cellDataRequest(int, int, QString &)), this,
            SLOT(hdrListDtGridDataEvent(int, int, QString &)));

    connect(&hdrElstDtGrid, SIGNAL(cellDataRequest(int, int, QString &)), this,
            SLOT(hdrElstDtGridDataEvent(int, int, QString &)));

    connect(&hdrElstDtGrid, SIGNAL(headerEvent(int)), this,
            SLOT(hdrElstDtGridHeaderEvent(int)));

    connect(&ProcParmDlg, SIGNAL(changedEvent()), this, SLOT(procParmEvent()));

    connect(&AxisDlg, SIGNAL(changedEvent()), this, SLOT(axesDlgEvent()));

    connect(&EdHdrDlg, SIGNAL(changedEvent()), this, SLOT(hdreDlgEvent()));

    connect(&hdrListDtGrid, SIGNAL(headerEvent(int)), this,
            SLOT(hdrListDtGridHeaderEvent(int)));

    /*
        connect
                (
                    &seisSct,
                    SIGNAL(epers(int)),
                    this,
                    SLOT(x_pers(int))
                    );
    */

    hdrsScrl->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    hdrsScrl->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    timeScrl->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    timeScrl->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    timeRightScrl->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    timeRightScrl->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    hdrsBottomScrl->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    hdrsBottomScrl->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    seisScrl->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    seisScrl->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    QGridLayout *seisLayout;

    seisLayout = new QGridLayout;

    seisLayout->setMargin(GfxStyle::ZeroLayoutMargin);
    seisLayout->setSpacing(GfxStyle::ZeroLayoutSpacing);

    seisLayout->addWidget(&hlabView, 0, 0);
    seisLayout->addWidget(timeScrl, 1, 0);
    seisLayout->addWidget(hdrsScrl, 0, 1);
    seisLayout->addWidget(seisScrl, 1, 1);
    seisLayout->addWidget(hdrsBottomScrl, 2, 1);
    seisLayout->addWidget(timeRightScrl, 1, 2);
    seisLayout->addWidget(horizontalAxisScrollBar, 3, 0, 1, 3);
    seisLayout->addWidget(verticalAxisScrollBar, 0, 3, 3, 1);
    seisLayout->addWidget(axisScrollBarCorner, 3, 3);
    seisLayout->setColumnStretch(1, 1);
    seisLayout->setRowStretch(1, 1);

    ui->seisFrame->setLayout(seisLayout);
    ui->seisFrame->setMouseTracking(true);

    GetRegInfo();

    setWindowTitle(QString("SeiSeeMp (") + QString(__DATE__) + QString(")"));

    // double   v[3] = {-1,0,1};
    QRgb c[3];

    c[0] = QColor(0, 0, 255).rgb();
    c[1] = QColor(255, 255, 255).rgb();
    c[2] = QColor(255, 0, 0).rgb();

    checkTxtHdrChange();
    checkBinHdrChange();

    SetSearchControls(true);

    ui->seisFrame->setVisible(false);

    setAcceptDrops(true);
    qApp->installEventFilter(this);
    setupSpectrumTools();

    //    exprList["CDP"] = SeisTrExpr("H(21,4)");
    //    exprList["SP" ] = SeisTrExpr("L-N+1");

    // CreatePalette24(c,v,-1,1,rgb,3); !!!
}

void MainWindow::hdrListDtGridDataEvent(int r, int c, QString &v)
{
    int itm = hdrListDtGrid.colTag(c);

    ////

    double val = seisSrc.Th(r, itm);

    int ival = val;
    if (ival == val)
        v.sprintf("%d", ival);
    else
        v.sprintf("%g", val);
}

void MainWindow::hdrElstDtGridDataEvent(int r, int c, QString &v)
{
    int itm = hdrElstDtGrid.colTag(c);
    SeisFile *sf = seisSrc.Sfile();

    double val;
    bool err = false;

    if (c == 0) {
        val = r + 1;
    } else if (c & 1) {
        val = seisSrc.Th(r, itm);
    } else {
        int n = (c - 1) >> 1;

        QString name = hdrElstDtGrid.colLabel(n * 2 + 1);

        val = 0;

        if (exprList.contains(name)) {
            SeisTrExpr *expr = &exprList[name];
            val = sf->Re(r, expr);
            if (expr->Error())
                err = true;
        } else {
            val = 0;
            err = true;
        }
    }

    if (err) {
        v = "";
    } else {
        int ival = val;
        if (ival == val)
            v.sprintf("%d", ival);
        else
            v.sprintf("%g", val);
    }
}

void MainWindow::txtEditChanged()
{
    checkTxtHdrChange();
}

void MainWindow::txtEditKeyEvent(int tag, QKeyEvent *event)
{
    //    qDebug() << "key=" << event->key();

    Q_UNUSED(tag);

    bool ins = ui->TxtHdrEdit->overwriteMode();

    if (event->key() == Qt::Key_Insert)
        ui->TxtHdrEdit->setOverwriteMode(!ins);

    if (ui->TxtHdrEdit->overwriteMode())
        ui->txtIns->setText("OVR");
    else
        ui->txtIns->setText("INS");
}

void MainWindow::edWhellEvent(int tag, QWheelEvent *event)
{
    double xs, ys;
    int xo, yo;
    double d = event->delta();
    double z;

    if (tag == 1) {
        z = 1 + 0.01 * fabs(d);
        if (d < 0)
            z = 1 / z;
        //      double g = seisSct.Gw()*z;
        double g = seisSct.Gw() * z;
        seisSct.setGc(g);
        seisSct.setGw(g);
        FillEdits();
    } else if (tag == 2) {
        GetZoom(xs, ys, xo, yo);
        z = 1 + 0.002 * fabs(d);
        if (d < 0)
            z = 1 / z;
        ys = ys * z;
        SetZoomC(xs, ys, 0, 0);
    } else if (tag == 3) {
        GetZoom(xs, ys, xo, yo);
        z = 1 + 0.002 * fabs(d);
        if (d < 0)
            z = 1 / z;
        xs = xs * z;
        SetZoomC(xs, ys, 0, 0);
    }
}

void MainWindow::execProc(SeisFile *sf, int ns, double si, float *smp)
{
    Q_UNUSED(sf);

    int n;
    float maxa;

    int rc = 0;

    if (ui->ckFilt->isChecked())
        BandPassFilter(smp, smp, _f1, _f2, _f3, _f4, si, ns);

    if (ui->ckAgc->isChecked()) {
        try {
            n = round(_agcw * 1e-3 / si);
            if (n > ns)
                n = ns;
        } catch (...) {
            n = -1;
        }

        if (n > 0) {
            maxa = MaxAmp(smp, ns);
            Normalize(smp, maxa, ns);
            Agc(smp, n, ns, _agcType);
            maxa = MaxAmp(smp, ns);
            Normalize(smp, maxa, ns);
        }
    } else if (ui->ckNorm->isChecked()) {
        maxa = MaxAmp(smp, ns);
        Normalize(smp, maxa, ns);
    }

    rc = 1;
}

MainWindow::~MainWindow()
{
    if (velocityDialog) {
        velocityDialog->shutdown();
        delete velocityDialog;
        velocityDialog = nullptr;
    }
    if (fkDialog) fkDialog->shutdown();
    if (frequencyDialog) frequencyDialog->shutdown();
    if (m_exportThread && m_exportThread->isRunning()) {
        if (m_exportCancelFlag)
            m_exportCancelFlag->store(true);
        m_exportThread->wait();
    }
    /*
        if(WorkThread)
        {
            if(WorkThread->isRunning())
            {
                WorkThread->Stop();
                WorkThread->wait();
            }
            delete WorkThread;
        }
    */
    delete ui;
}

void MainWindow::SetZoomC(double xs, double ys, int xc, int yc)
{
    double xsp, ysp;
    int xop, yop;

    GetZoom(xsp, ysp, xop, yop);

    double newXs = xs == 0 ? xsp : xs;
    double newYs = ys == 0 ? ysp : ys;
    const double requestedXs = newXs;
    const double requestedYs = newYs;
    const bool xChanged = newXs != xsp;
    const bool yChanged = newYs != ysp;
    const bool zoomingBothIn = newXs > xsp && newYs > ysp;
    const bool zoomingBothOut = newXs < xsp && newYs < ysp;
    ClampZoom(newXs, newYs);

    const auto maxScaleForSize = [](double baseSize) {
        if (!std::isfinite(baseSize) || baseSize <= 0)
            return std::numeric_limits<double>::infinity();
        return static_cast<double>(QWIDGETSIZE_MAX - 2) / baseSize;
    };
    const double maxXs = maxScaleForSize(seisSct.WidthPix());
    const double maxYs = maxScaleForSize(timeAxis.HeightPix());
    const bool reachedZoomLimit =
        (newXs > xsp && requestedXs >= maxXs) ||
        (newYs > ysp && requestedYs >= maxYs);

    if (xChanged && yChanged && zoomingBothIn) {
        const double scaleFactor =
            qMin(newXs / xsp, newYs / ysp);
        newXs = xsp * scaleFactor;
        newYs = ysp * scaleFactor;
    } else if (xChanged && yChanged && zoomingBothOut) {
        const double scaleFactor =
            qMax(newXs / xsp, newYs / ysp);
        newXs = xsp * scaleFactor;
        newYs = ysp * scaleFactor;
    }

    if (reachedZoomLimit) {
        showScreenshotToast(
            this, tr("Zoom limit reached"),
            tr("The maximum zoom level has been reached. Use Save As to crop "
               "and reopen the data for greater magnification."),
            ToastPreset::WARNING);
    }

    const auto toScrollOffset = [](double offset) {
        const double boundedOffset =
            qBound(0.0, offset, static_cast<double>(QWIDGETSIZE_MAX));
        return qRound(boundedOffset);
    };
    const double newXOffset = (xop + xc) / xsp * newXs - xc;
    const double newYOffset = (yop + yc) / ysp * newYs - yc;

    SetZoom(newXs, newYs, toScrollOffset(newXOffset),
            toScrollOffset(newYOffset));
}

void MainWindow::sclZoomV(double, double zy, int xc, int yc)
{
    sclZoom(1, zy, xc, yc);
}

void MainWindow::sclZoomH(double zx, double, int xc, int yc)
{
    sclZoom(zx, 1, xc, yc);
}

void MainWindow::winZoom(QRect r)
{
    double xsp, ysp;
    int xo, yo;

    GetZoom(xsp, ysp, xo, yo);

    QWidget *viewport = seisScrl->viewport();
    const QSize viewportSize = viewport->size();
    if (viewportSize.width() <= 0 || viewportSize.height() <= 0)
        return;

    const QRect viewportRect(QPoint(0, 0), viewportSize);
    const QRect selection =
        r.translated(-viewport->pos()).normalized().intersected(viewportRect);
    if (selection.width() <= 1 || selection.height() <= 1)
        return;

    const double requestedXs =
        xsp * viewportSize.width() / selection.width();
    const double requestedYs =
        ysp * viewportSize.height() / selection.height();
    double xs = requestedXs;
    double ys = requestedYs;
    ClampZoom(xs, ys);
    if (xs < requestedXs || ys < requestedYs) {
        showScreenshotToast(
            this, tr("Zoom limit reached"),
            tr("Select a larger area, or use Save As to crop and reopen the "
               "data for greater magnification."),
            ToastPreset::WARNING);
        return;
    }

    const double newXOffset =
        (xo + selection.left()) / xsp * xs;
    const double newYOffset =
        (yo + selection.top()) / ysp * ys;
    const auto toScrollOffset = [](double offset) {
        return qRound(qBound(0.0, offset,
                             static_cast<double>(QWIDGETSIZE_MAX)));
    };

    SetZoom(xs, ys, toScrollOffset(newXOffset),
            toScrollOffset(newYOffset));
}

void MainWindow::sclZoom(double zx, double zy, int xc, int yc)
{
    double xs, ys;
    int xo, yo;

    GetZoom(xs, ys, xo, yo);

    SetZoomC(xs * zx, ys * zy, xc, yc);
}

void MainWindow::ChangeDataDir(QString Dname, QString Find, bool addToHistory)
{
    emit stop_dirs();

    const QString normalizedNewDir =
        QDir::cleanPath(QFileInfo(Dname).absoluteFilePath());
    const QString normalizedCurrentDir =
        curDir.isEmpty()
            ? QString()
            : QDir::cleanPath(QFileInfo(curDir).absoluteFilePath());
    if (addToHistory && !curDir.isEmpty() &&
        normalizedCurrentDir != normalizedNewDir) {
        m_directoryHistory.push(normalizedCurrentDir);
    }

    addRecentDirectory(Dname);
    curDir = Dname;
    ui->goBackBtn->setEnabled(!m_directoryHistory.isEmpty());
    MetricsDlg.curDir = QDir(curDir).absolutePath();

    find = Find;

    QThread *thread = new QThread;
    DirScanWorker *worker = new DirScanWorker(Dname);
    worker->moveToThread(thread);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
    connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
    connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
    connect(worker, SIGNAL(edir(DirList)), this, SLOT(x_dir(DirList)));
    connect(worker, SIGNAL(eprogr(int, QString)), this,
            SLOT(x_progr(int, QString)));
    connect(worker, SIGNAL(efin(QString)), this, SLOT(x_fin(QString)));

    connect(this, SIGNAL(stop_dirs()), worker, SLOT(stop()),
            Qt::DirectConnection);

    thread->start();
}

void MainWindow::on_menu_Recent_Folders_aboutToShow()
{
    ui->menu_Recent_Folders->clear();
    QStringList validDirectories;
    for (const QString &directory : m_recentDirectories) {
        const QFileInfo info(directory);
        if (!info.exists() || !info.isDir())
            continue;

        const QString normalized =
            QDir::cleanPath(info.absoluteFilePath());
        if (validDirectories.contains(normalized) ||
            validDirectories.size() >= 10)
            continue;

        validDirectories.append(normalized);
    }

    if (validDirectories != m_recentDirectories) {
        m_recentDirectories = validDirectories;
        QSettings settings("WW", "SeiSeeMp");
        settings.setValue("RecentDirectories", m_recentDirectories);
    }

    if (m_recentDirectories.isEmpty()) {
        QAction *emptyAction =
            ui->menu_Recent_Folders->addAction(tr("No Recent Folders"));
        emptyAction->setEnabled(false);
        return;
    }

    for (const QString &directory : m_recentDirectories) {
        QAction *action = ui->menu_Recent_Folders->addAction(
            QDir::toNativeSeparators(directory));
        action->setData(directory);
    }
}

void MainWindow::on_menu_Recent_Folders_triggered(QAction *action)
{
    const QString directory = action->data().toString();
    if (!directory.isEmpty())
        ChangeDataDir(directory);
}

void MainWindow::on_menu_Export_DPI_triggered(QAction *action)
{
    m_exportDpi = action->data().toInt();
    if (fkDialog)
        fkDialog->setExportDpi(m_exportDpi);
    if (frequencyDialog)
        frequencyDialog->setExportDpi(m_exportDpi);
}

void MainWindow::addRecentDirectory(const QString &directory)
{
    const QFileInfo info(directory);
    if (!info.exists() || !info.isDir())
        return;

    const QString normalized = QDir::cleanPath(info.absoluteFilePath());
    m_recentDirectories.removeAll(normalized);
    m_recentDirectories.prepend(normalized);
    while (m_recentDirectories.size() > 10)
        m_recentDirectories.removeLast();

    QSettings settings("WW", "SeiSeeMp");
    settings.setValue("RecentDirectories", m_recentDirectories);
}

void MainWindow::x_dir(DirList dlist)
{
    FillDirGrid(dlist);
    ShowProgress("", -1);
}

void MainWindow::x_delay(int dmin, int dmax)
{
    // qDebug() << dmin << dmax;
    _dly_min = dmin;
    _dly_max = dmax;

    InitSeisView();
}

void MainWindow::x_progr(int pers, QString mess)
{
    ShowProgress(mess, pers);
}

void MainWindow::x_fin(QString mess)
{
    ShowProgress(mess, -1);
}

void MainWindow::ScanLtod()
{
    /*
        if(WorkThread)
        {
            if(WorkThread->isRunning())
            {
                WorkThread->Stop();
                WorkThread->wait();
            }
            delete WorkThread;
        }

        ShowProgress("Scanning LTOD tape image ...", 0);

        LtdScanThread* LtdScaner = new LtdScanThread();

        WorkThread = LtdScaner;

        LtdScaner->Read(curFileName, this);
    */
}

void MainWindow::FillDirGrid(QList<DirItem> list)
{
    int ni, nr;

    dlist = list;

    ni = dlist.count();

    dirGrid.setRowCount(ni);

    for (nr = 0; nr < ni; nr++) {
        DirItem di = dlist[nr];

        if (di.ftype == 0) // DIR
        {
            dirGrid.setCell(nr, 0, di.fname);
            dirGrid.setImgName(nr, 0, ":/images/Dir.png");
            // dirGrid.setCell(nr,1,"");
            dirGrid.setCell(nr, 1, "DIR");
            dirGrid.setTag(nr, 0, 0);
        } else if (di.ftype == 10) // SeisFile
        {
            int type = di.type;

            if (type) {
                QString fn = di.fname;
                type = di.type;

                dirGrid.setTag(nr, 0, 1);
                dirGrid.setTag(nr, 1, type);

                dirGrid.setCell(nr, 0, fn);
                dirGrid.setCellToolTip(nr, 0, fn);
                // dirGrid.setCell(nr, 1, "");

                if (type == 1) {
                    dirGrid.setImgName(nr, 0, ":/images/segyfile.png");
                    dirGrid.setCell(nr, 1, "SEG-Y");
                } else if (type == 2) {
                    dirGrid.setImgName(nr, 0, ":/images/sufile.png");
                    dirGrid.setCell(nr, 1, "SU");
                } else if (type == 3) {
                    dirGrid.setImgName(nr, 0, ":/images/cstfile.png");
                    dirGrid.setCell(nr, 1, "CST");
                }
            }
        }
    }

    int nf = -1;

    if (find != "") {
        for (nr = 0; nr < ni; nr++) {
            QString name = dirGrid.Cell(nr, 0);
            if (name == find) {
                nf = nr;
                break;
            }
        }

        if (nf >= 0) {
            dirGrid.setCurCell(nf);
            return; // Keep the requested file selected instead of immediately selecting "..".
        } else {
            return;
        }
    }

    dirGrid.setCurCell(0);
    //  dirGrid.setCurCell(nf);
}

void MainWindow::SelectTrace(int it)
{
    if (it >= 0 && it < seisSrc.Nt()) {
        int trcn = seisSrc.Th(it, 0);

        char s[2048];

        sprintf(s, "Trace %d", trcn);

        m_statTrcn->setText(s);
        ui->InfoTab->setTabText(2, s);

        seisSct.setSLcolor(QColor(0, 0, 255).rgb());
        seisSct.setSelTr(it);

        for (int i = 0; i < trcHdrGrid.RowCount(); i++) {
            int val = seisSrc.Th(it, i + 1);
            QString v;
            v.sprintf("%d", val);

            trcHdrGrid.setCell(i, 0, v);
        }

        trcDatGrid.setRowCount(seisSrc.Ns());

        SeisFile *sf = seisSrc.Sfile();
        float *smp = sf->Rs(it);
        const double timeOriginMs =
            sf->Dly() && sf->ThIdx("DELRECT") >= 0
                ? sf->Th(it, "DELRECT")
                : 0.0;

        if (smp)
            for (int i = 0; i < trcDatGrid.RowCount(); i++) {
                double val = smp[i];

                QString v;
                v.sprintf("%10.6f", val);

                trcDatGrid.setCell(i, 0, QString::number(i));
                trcDatGrid.setCell(
                    i, 1,
                    QString::number(timeOriginMs + i * sf->Si() * 1000.));
                trcDatGrid.setCell(i, 2, v);
            }

        busy = true;
        //      hdrListDtGrid.setCurCell(it);
        hdrListDtGrid.setCurRow(it);

        busy = false;
    } else {
        seisSct.setSelTr(-1);
        for (int i = 0; i < trcHdrGrid.RowCount(); i++) {
            trcHdrGrid.setCell(i, 0, "");
            ui->InfoTab->setTabText(2, "Trace");
            hdrListDtGrid.setCurCell(-1);
        }
    }

    SetTrEdCurVal();
    emit traceSelectionChanged(it >= 0 && it < seisSrc.Nt() ? it + 1 : 0);
}

void MainWindow::viewMouseEvent(QMouseEvent *event)
{
    if (event->type() == QEvent::MouseMove) {
        int x = event->x() - seisView.x();
        int y = event->y() - seisView.y();
        double it = round(seisSct.pix2x(x));
        const int traceCount = seisSrc.Nt();
        const int sampleCount = seisSrc.Ns();
        const double sampleInterval = seisSrc.Si();
        const double timeOrigin = seisSrc.To();
        const double cursorTime = seisSct.pix2y(y);
        // 设置时间随鼠标显示
        const double displaySamplePosition = sampleInterval > 0
                                                 ? (cursorTime - timeOrigin) /
                                                       sampleInterval
                                                 : -1;
        int displaySample = -1;
        if (displaySamplePosition >= 0 &&
            displaySamplePosition < sampleCount) {
            displaySample =
                qBound(0, qRound(displaySamplePosition), sampleCount - 1);
            m_statTime->setText(
                Tprintf("Time= %.12g",
                        (timeOrigin + displaySample * sampleInterval) * 1000));
        } else {
            m_statTime->setText("Time=");
        }

        const bool validCursorTrace = it >= 0 && it < traceCount;
        const int cursorTrace =
            validCursorTrace ? static_cast<int>(it) : -1;

        // 设置振幅随鼠标显示
        m_statAmp->setText("Amp=");
        if (displaySample >= 0 && validCursorTrace) {
            Ttr trace = seisSrc.Tt(cursorTrace);
            if (trace._buf && trace._smp) {
                m_statAmp->setText(
                    Tprintf("Amp= %g",
                            static_cast<double>(trace[displaySample])));
            }
        }

        const bool traceDataVisible =
            ui->InfoTab->currentWidget() == ui->TrcTab &&
            ui->TracePg->currentWidget() == ui->TrcDatTab;
        const int selectedTrace = seisSct.selTr();
        // 设置数据表格随鼠标显示
        if (traceDataVisible && displaySample >= 0 &&
            selectedTrace >= 0 && selectedTrace < traceCount) {
            const Ttr trace = seisSrc.Tt(selectedTrace);
            const int tableSample = displaySample - trace._dly;
            if (tableSample >= 0 && tableSample < trcDatGrid.RowCount()) {
                if (trcDatGrid.curRow() != tableSample) {
                    trcDatGrid.setCurCell(tableSample);
                    trcDatGrid.selectRow(tableSample);
                }
                trcDatGrid.scrollTo(
                    trcDatGrid.model()->index(tableSample, 0),
                    QAbstractItemView::PositionAtCenter);
            }
        }

        if (validCursorTrace) {
            int trcn = seisSrc.Th(cursorTrace, 0);
            m_statTrcn->setText(Tprintf("Trace %d", trcn));
        } else {
            m_statTrcn->setText(Tprintf("Trace "));
        }
    } else if (event->type() == QEvent::MouseButtonPress &&
               event->button() == Qt::LeftButton) {
        int x = event->x() - seisView.x();
        ;

        int xa = 0;
        int xb;
        // int n;

        xb = xa + seisSct.WidthView();

        if (x >= xa && x <= xb) {
            int it = round(seisSct.pix2x(x));

            SelectTrace(it);
        } else {
            SelectTrace(-1);
        }
    }
}

void MainWindow::SetHdrDatList()
{
    SeisFile *sf = seisSrc.Sfile();
    if (!sf)
        return;

    TrHdrDef *h;
    QString sidx;
    int sel = -1;

    int i, j;
    int l = 0;

    sidx = ui->cbSidx->currentText();

    if (sidx == "Trace")
        sel = 0;

    hdrListCk.clear();
    ui->cbSidx->clear();

    ui->cbSidx->addItem("Trace");

    for (i = 0; i < hdrListCkGrid.RowCount(); i++) {
        if (hdrListCkGrid.Check(i, 0)) {
            l++;
        }
    }

    hdrListDtGrid.setColCount(l + 1);

    if (sel >= 0)
        ui->cbSidx->setCurrentIndex(sel);
    hdrListDtGrid.setRowCount(sf->Nt());

    for (i = 0, j = 1; i < hdrListCkGrid.RowCount(); i++) {
        if (hdrListCkGrid.Check(i, 0)) {
            h = sf->THdef(i + 1);

            QString name = h->name;

            hdrListDtGrid.setColLabel(j, name);
            hdrListDtGrid.setColWidthInCharacters(
                j, GfxStyle::TraceHeaderValueCharacterCount);
            hdrListDtGrid.setColTag(j, i + 1);
            hdrListCk.set(name);
            ui->cbSidx->addItem(name);
            if (sidx == name)
                sel = j;
            j++;
        }
    }
}

void MainWindow::SetHdrDatElst()
{
    SeisFile *sf = seisSrc.Sfile();
    if (!sf)
        return;

    TrHdrDef *h;
    QString sidx;
    //  int       sel = -1;

    int i, j;
    int l = 0;

    //  sidx = ui->cbSidx->currentText();

    //  if(sidx=="Trace") sel=0;

    hdrElstCk.clear();
    //  ui->cbSidx->clear();

    //  ui->cbSidx->addItem("Trace");

    for (i = 0; i < hdrElstCkGrid.RowCount(); i++) {
        if (hdrElstCkGrid.Check(i, 0)) {
            l++;
        }
    }

    hdrElstDtGrid.setColCount(l * 2 + 1);

    // if(sel>=0) ui->cbSidx->setCurrentIndex(sel);
    hdrElstDtGrid.setRowCount(sf->Nt());

    for (i = 0, j = 1; i < hdrElstCkGrid.RowCount(); i++) {
        if (hdrElstCkGrid.Check(i, 0)) {
            h = sf->THdef(i + 1);

            QString name = h->name;

            hdrElstDtGrid.setColLabel(j, name);
            hdrElstDtGrid.setColWidthInCharacters(
                j, GfxStyle::TraceHeaderValueCharacterCount);
            hdrElstDtGrid.setColTag(j, i + 1);
            hdrElstCk.set(name);
            //          ui->cbSidx->addItem(name);
            //          if(sidx==name) sel=j;
            j++;

            QString e = "";
            //          if(exprList.contains(name))
            //          e=exprList[name].ExprString();
            if (exprList.contains(name))
                e = exprList[name].ExprString();

            hdrElstDtGrid.setColLabel(j, e);
            hdrElstDtGrid.setColWidthInCharacters(
                j, GfxStyle::TraceHeaderValueCharacterCount);
            hdrElstDtGrid.setColTag(j, i + 1);
            j++;
        }
    }

    //  if(sel>=0) ui->cbSidx->setCurrentIndex(sel);
    //  hdrElstDtGrid.setRowCount(sf->Nt());
}

void MainWindow::hdrListCkEvent(int row, int mode)
{
    Q_UNUSED(row);

    if (mode != 4) {
        return;
    }

    SetHdrDatList();
}

void MainWindow::hdrElstCkEvent(int row, int mode)
{
    Q_UNUSED(row);

    if (mode != 4) {
        return;
    }

    SetHdrDatElst();
}

void MainWindow::hdrListDtGridEvent(qint64 row, int mode)
{
    if (mode == 1) {
        if (busy)
            return;

        SelectTrace(row);

        int x = seisSct.x2fpix(row);

        double xs, ys;
        int xo, yo;

        GetZoom(xs, ys, xo, yo);

        double ws = seisScrl->width() / 2;

        SetZoom(xs, ys, x - ws, yo);
    }
}

void MainWindow::dirGridEvent(int row, int mode)
{
    QString name = dirGrid.Cell(row, 0);
    int tag = dirGrid.Tag(row, 0);
    int frm = dirGrid.Tag(row, 1);

    m_statTime->setText("Time=");
    // m_statAmp ->setText("Amp="  );

    const bool openingDirectory =
        mode == 2 && tag == 0 && name != "." && name != "..";
    const bool openingFile = mode == 1 && tag == 1;
    if (openingDirectory || openingFile) {
        const QString path = QDir(curDir).filePath(name);
        const QFileInfo info(path);
        if (!info.exists() ||
            (openingDirectory && !info.isDir()) ||
            (openingFile && !info.isFile())) {
            ChangeDataDir(curDir);
            showScreenshotToast(
                this, tr("Data no longer available"),
                tr("The selected data no longer exists:\n%1").arg(path),
                ToastPreset::WARNING);
            return;
        }
    }

    if (mode == 2) {
        // m_statSp   ->setText("SP="  );

        curFn = "";

        setWindowTitle("");
        if (tag == 0) {
            if (name == "..") {
                QDir dir(curDir);

                QString name = dir.dirName();

                dir.cdUp();

                QString dirname = dir.absolutePath();

                ChangeDataDir(dirname, name);
            } else if (name == ".") {
                QDir dir(curDir);

                QString name = QFileInfo(curFileName).fileName();

                QString dirname = dir.absolutePath();

                ChangeDataDir(dirname, name);
            } else {
                ChangeDataDir(curDir + "/" + name);
            }
        } else if (tag == 2) {
            // curFileName = curDir+"/"+name;
            // ScanLtod();
        }
    } else if (mode == 1 && tag == 1) {
        setWindowTitle("");
        curFileName = curDir + "/" + name;

        OpenSeisFile(frm);
    } else if (mode == 1 && tag == 3 && frm > 0) {
        setWindowTitle("");
        // ReadSegdInLtod(row);
    } else if (mode == 1) {
        // m_statSp   ->setText("SP="  );

        curFn = "";

        setWindowTitle(QString("Dir: ") + curDir);

        Clear();
    }
}

void MainWindow::showFileContextMenu(MyStringTable *grid,
                                     const QPoint &position,
                                     bool comparisonGridMenu)
{
    const QModelIndex index = grid->indexAt(position);
    if (!index.isValid())
        return;

    const int row = index.row();
    QString fullPath;
    int type = 0;
    if (comparisonGridMenu) {
        if (row < 0 || row >= comparisonFiles.size())
            return;
        fullPath = comparisonFiles.at(row).path;
        type = comparisonFiles.at(row).type;
    } else {
        if (grid->Tag(row, 0) != 1)
            return;
        const QString fileName = grid->Cell(row, 0);
        fullPath = QFileInfo(QDir(curDir).filePath(fileName)).absoluteFilePath();
        type = static_cast<int>(grid->Tag(row, 1));
    }

    grid->setCurrentIndex(index);
    const QString fileName = QFileInfo(fullPath).fileName();
    QMenu menu(grid);
    QAction *copyNameAction = menu.addAction(tr("Copy file name"));
    QAction *copyPathAction = menu.addAction(tr("Copy full path"));
    QAction *openFolderAction = menu.addAction(tr("Open containing folder"));
    QAction *comparisonAction = nullptr;
    QAction *removeAction = nullptr;
    if (comparisonGridMenu) {
        removeAction = menu.addAction(tr("Remove from comparison"));
    } else {
        comparisonAction = menu.addAction(tr("Add to comparison"));
        comparisonAction->setEnabled(comparisonRowForPath(fullPath) < 0);
    }

    connect(copyNameAction, &QAction::triggered, this, [fileName]() {
        QApplication::clipboard()->setText(fileName);
    });
    connect(copyPathAction, &QAction::triggered, this, [fullPath]() {
        QApplication::clipboard()->setText(fullPath);
    });
    const QString containingFolder = QFileInfo(fullPath).absolutePath();
    connect(openFolderAction, &QAction::triggered, this,
            [this, containingFolder]() {
                if (!QDesktopServices::openUrl(
                        QUrl::fromLocalFile(containingFolder))) {
                    QMessageBox::warning(
                        this, tr("Unable to open folder"),
                        tr("Could not open the folder containing this file."));
                }
            });
    if (comparisonAction) {
        connect(comparisonAction, &QAction::triggered, this,
                [this, fullPath, type]() {
                    addToComparison(fullPath, type);
                });
    }
    if (removeAction) {
        connect(removeAction, &QAction::triggered, this,
                [this, row]() { removeFromComparison(row); });
    }

    menu.exec(grid->viewport()->mapToGlobal(position));
}

QString MainWindow::normalizedComparisonPath(const QString &path) const
{
    const QFileInfo info(path);
    QString normalizedPath = info.canonicalFilePath();
    if (normalizedPath.isEmpty())
        normalizedPath = info.absoluteFilePath();
    return QDir::cleanPath(normalizedPath);
}

int MainWindow::comparisonRowForPath(const QString &path) const
{
    const QString normalizedPath = normalizedComparisonPath(path);
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#endif
    for (int row = 0; row < comparisonFiles.size(); ++row) {
        if (comparisonFiles.at(row).path.compare(normalizedPath, sensitivity) ==
            0) {
            return row;
        }
    }
    return -1;
}

void MainWindow::addToComparison(const QString &path, int type)
{
    if (type < 1 || type > 3)
        return;

    const int existingRow = comparisonRowForPath(path);
    if (existingRow >= 0) {
        comparisonGrid.setCurCell(existingRow);
        return;
    }

    ComparisonFile file;
    file.path = normalizedComparisonPath(path);
    file.type = type;
    comparisonFiles.append(file);
    refreshComparisonGrid();
    comparisonGrid.setCurCell(comparisonFiles.size() - 1);
}

void MainWindow::removeFromComparison(int row)
{
    if (row < 0 || row >= comparisonFiles.size())
        return;

    comparisonFiles.removeAt(row);
    refreshComparisonGrid();
    if (!comparisonFiles.isEmpty())
        comparisonGrid.setCurCell(qMin(row, comparisonFiles.size() - 1));
}

void MainWindow::refreshComparisonGrid()
{
    comparisonGrid.setRowCount(comparisonFiles.size());
    for (int row = 0; row < comparisonFiles.size(); ++row) {
        const ComparisonFile &file = comparisonFiles.at(row);
        const QFileInfo info(file.path);
        const QString shortcut =
            row < 9 ? QString::number(row + 1)
                    : row == 9 ? QStringLiteral("0") : QString();
        comparisonGrid.setCell(row, 0, shortcut);
        comparisonGrid.setCell(row, 1, info.fileName());
        comparisonGrid.setCellToolTip(row, 1, file.path);
        comparisonGrid.setTag(row, 1, 1);
        comparisonGrid.setTag(row, 2, file.type);
        if (file.type == 1) {
            comparisonGrid.setImgName(row, 1,
                                      ":/images/segyfile.png");
            comparisonGrid.setCell(row, 2, "SEG-Y");
        } else if (file.type == 2) {
            comparisonGrid.setImgName(row, 1,
                                      ":/images/sufile.png");
            comparisonGrid.setCell(row, 2, "SU");
        } else {
            comparisonGrid.setImgName(row, 1,
                                      ":/images/cstfile.png");
            comparisonGrid.setCell(row, 2, "CST");
        }
    }

    const bool wasHidden = comparisonGroup->isHidden();
    comparisonGroup->setVisible(!comparisonFiles.isEmpty());
    if (wasHidden && !comparisonFiles.isEmpty()) {
        QTimer::singleShot(0, this, [this]() {
            const int availableHeight =
                comparisonSplitter->contentsRect().height() -
                comparisonSplitter->handleWidth();
            if (availableHeight <= 0)
                return;

            const int directoryHeight = availableHeight * 2 / 3;
            comparisonSplitter->setSizes(
                QList<int>() << directoryHeight
                             << availableHeight - directoryHeight);
        });
    }
}

void MainWindow::openComparisonFile(int row)
{
    if (row < 0 || row >= comparisonFiles.size())
        return;

    setWindowTitle("");
    curFileName = comparisonFiles.at(row).path;
    OpenSeisFile(comparisonFiles.at(row).type);
}

void MainWindow::xprint(QPlainTextEdit *edit, QString str)
{
    edit->moveCursor(QTextCursor::End);
    edit->insertPlainText(str);
    edit->moveCursor(QTextCursor::End);
}

int MainWindow::xprintf(QPlainTextEdit *edit, const char *fmt, ...)
{
    char buffer[2048];
    va_list argptr;
    int cnt;

    va_start(argptr, fmt);
    cnt = vsnprintf(buffer, 2047, fmt, argptr);
    va_end(argptr);

    xprint(edit, buffer);

    return cnt;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_batchScreenshotRunning || findChild<BatchScreenshotDialog *>()) {
        event->ignore();
        return;
    }
    if (velocityDialog)
        velocityDialog->close();
    if (fkDialog) fkDialog->close();
    if (frequencyDialog) frequencyDialog->close();
    MetricsDlg.shutdown();
    if (m_exportInProgress) {
        m_closeAfterExport = true;
        m_exportCancellationRequested = true;
        if (m_exportCancelFlag)
            m_exportCancelFlag->store(true);
        m_exportStatus->setText(tr("Cancelling export before closing..."));
        event->ignore();
        return;
    }

    SaveRegInfo();
    AboutDlg.close();
    AxisDlg.close();
    DiffDlg.close();
    MetricsDlg.close();
    EdHdrDlg.close();
    ProcParmDlg.close();
    SaveAsDlg.close();
    QMainWindow::closeEvent(event);
}

void MainWindow::ShowProgress(QString mes, int pers)
{
    if (pers < 0) {
        progressBar->setValue(0);
        // progressBar->setVisible(false);
        m_statMess->setStyleSheet("");
        m_statMess->setText(mes);
    } else {
        progressBar->setValue(pers);
        // if(!progressBar->isVisible()) progressBar->setVisible(true);

        if (mes != "")
            m_statMess->setStyleSheet(
                "QLabel { background-color : lime; color : black; }");
        else
            m_statMess->setStyleSheet("");

        m_statMess->setText(mes);
    }
}

int MainWindow::checkBinHdrChange()
{
    // return:
    //  0 - not changed
    // -1 - data error
    //  1 - changed
    ui->btnBinRst->setVisible(true);
    ui->btnBinUpd->setVisible(true);

    int nr = binHdrGrid.RowCount();
    SeisFile *sf = seisSrc.Sfile();

    if (sf == NULL || !sf->Active() || nr < 1) {
        ui->btnBinRst->setEnabled(false);
        ui->btnBinUpd->setEnabled(false);
        dirGrid.setEnabled(true);
        return 0;
    }

    int n;

    int changed = 0;

    QVector<QString> vals;

    for (n = 0; n < nr; n++) {
        QString s = binHdrGrid.Cell(n, 0);
        vals.append(s);
    }

    changed = sf->binHed()->check(vals);

    if (changed == 1) {
        ui->btnBinRst->setEnabled(true);
        ui->btnBinUpd->setEnabled(true);
        dirGrid.setEnabled(false);
    } else {
        ui->btnBinRst->setEnabled(changed != 0);
        ui->btnBinUpd->setEnabled(false);
        dirGrid.setEnabled(true);
    }

    return changed;
}

void MainWindow::FillBinHdrGrid()
{
    SeisFile *sf = seisSrc.Sfile();

    if (sf == NULL || !sf->Active()) {
        binHdrGrid.setRowCount(0);
        return;
    }

    int n;

    busy = true;

    binHdrGrid.setRowCount(sf->binHed()->count());

    for (n = 0; n < sf->binHed()->count(); n++) {
        binHdrGrid.setCell(n, 0, sf->binHed()->sval(n)); //->binHed->sval(n));
        binHdrGrid.setCell(n, 1, sf->binHed()->name(n));
        binHdrGrid.setCell(n, 2, sf->binHed()->bstr(n));

        if (sf->binHed()->edit(n)) {
            binHdrGrid.setCellEdit(n, 0, true);
        } else {
            if (ui->ckTrEd->isChecked()) {
                binHdrGrid.setCellColor(n, 0, Qt::red);
                binHdrGrid.setCellEdit(n, 0, true);
            } else {
                binHdrGrid.setCellColor(n, 0, Qt::lightGray);
            }
        }
    }
    busy = false;
}

int MainWindow::ScanDelay()
{
    emit stop_dlys();

    SeisFile *sf = seisSrc.Sfile();

    _dly_min = 0;
    _dly_max = 0;

    if (!sf)
        return 0;

    if (sf->ThIdx("DELRECT") < 0)
        return 0;

    QThread *thread = new QThread;
    DelayScanWorker *worker = new DelayScanWorker(sf);
    worker->moveToThread(thread);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
    connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
    connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
    connect(worker, SIGNAL(edelay(int, int)), this, SLOT(x_delay(int, int)));
    connect(worker, SIGNAL(eprogr(int, QString)), this,
            SLOT(x_progr(int, QString)));
    connect(worker, SIGNAL(efin(QString)), this, SLOT(x_fin(QString)));
    connect(this, SIGNAL(stop_dlys()), worker, SLOT(stop()),
            Qt::DirectConnection);

    thread->start();

    return 0;
}

int MainWindow::OpenSeisFile(int frm, bool scanDelay)
{
    int n;

    emit stop_dlys();

    ClrUndoE();

    n = ui->InfoTab->currentIndex();

    SeisFile *sf = seisSrc.Sfile();

    seisSrc.setSfile(NULL);
    updateSpectrumSources();

    if (sf)
        delete sf;

    if (frm == 1) {
        sf = new SgyFile(this);
        ui->InfoTab->setTabEnabled(1, true);
    } else if (frm == 2) {
        sf = new SuFile(this);
        if (n == 1)
            ui->InfoTab->setCurrentIndex(0);
        ui->InfoTab->setTabEnabled(1, false);
    } else if (frm == 3) {
        if (n == 1)
            ui->InfoTab->setCurrentIndex(0);
        sf = new CstFile(this);
        ui->InfoTab->setTabEnabled(1, false);
    }

    connect(sf, SIGNAL(execProc(SeisFile *, int, double, float *)), this,
            SLOT(execProc(SeisFile *, int, double, float *)),
            Qt::DirectConnection);

    sf->setFname(curFileName);
    sf->setActive(true);
    ui->InfoTxt->clear();

    xprintf(ui->InfoTxt, "Summary Information\n");
    xprintf(ui->InfoTxt, "------------------------------\n");
    xprintf(ui->InfoTxt, "File name:\n%s\n", q2s(curFileName));

    setWindowTitle(curFileName);

    if (frm == 1) {
        xprintf(ui->InfoTxt, "File type: SEG-Y\n\n");

        if (sf->TxtCode() == 1)
            xprintf(ui->InfoTxt, "Text header encoding: EBCDIC\n");
        else
            xprintf(ui->InfoTxt, "Text header encoding: ASCII\n");

        hdrListCk.setListIdx(1);
        hdrAxisCk.setListIdx(1);
        TraceHdrsSet.setListIdx(1);
    } else if (frm == 2) {
        xprintf(ui->InfoTxt, "File type: SU\n");
        hdrListCk.setListIdx(1);
        hdrAxisCk.setListIdx(1);
        TraceHdrsSet.setListIdx(1);
    } else if (frm == 3) {
        xprintf(ui->InfoTxt, "File type: CST\n");
        hdrListCk.setListIdx(2);
        hdrAxisCk.setListIdx(2);
        TraceHdrsSet.setListIdx(2);
        // ui->BinHdrTab->hide();
    }

    if (sf->Swap() == 1)
        xprintf(ui->InfoTxt, "Byte order: Big endian\n");
    else
        xprintf(ui->InfoTxt, "Byte order: Little endian\n");

    xprintf(ui->InfoTxt, "\n");
    xprintf(ui->InfoTxt, "# Traces            : %d\n", sf->Nt());
    xprintf(ui->InfoTxt, "# Samples           : %d\n\n", sf->Ns());
    xprintf(ui->InfoTxt, "Sample Format       : %d", sf->Format());
    xprint(ui->InfoTxt, " - " + sf->FormatName() + "\n");
    xprintf(ui->InfoTxt, "Sample Interval (μs): %d\n", int(sf->Si() * 1000000));

    if (sf->Jnk())
        xprintf(ui->InfoTxt, "\nWarning: %d junk bytes at the end of file",
                sf->Jnk());

    ui->TxtHdrEdit->clear();
    ui->TxtHdrEdit->insertPlainText(sf->TxtHed());
    ui->TxtHdrEdit->document()->clearUndoRedoStacks();
    checkTxtHdrChange();
    checkBinHdrChange();

    QTextCursor tmpCursor = ui->TxtHdrEdit->textCursor();
    tmpCursor.movePosition(QTextCursor::Start, QTextCursor::MoveAnchor, 1);
    ui->TxtHdrEdit->setTextCursor(tmpCursor);
    on_TxtHdrEdit_cursorPositionChanged();

    ui->InfoTab->setTabText(2, "Trace");

    seisSrc.setSfile(sf);
    updateSpectrumSources();

    _dly_min = 0;
    _dly_max = 0;

    if (scanDelay && ui->ckDly->isChecked() && sf->ThIdx("DELRECT") >= 0) {
        ScanDelay();

        return 0;
    }

    InitSeisView();

    return 0;
}

int MainWindow::InitSeisView()
{
    SeisFile *sf = seisSrc.Sfile();

    if (ui->ckDly->isChecked()) {
        sf->setDly(1);
    } else {
        sf->setDly(0);
    }

    ui->ckTrEd->setChecked(false);
    seisSct.setSelTr(-1);

    seisSct.setXs(1);
    seisSct.setYs(10);

    hdrsAxis.setXs(1);
    hdrsAxis.setYs(10);
    hdrsBottomAxis.setXs(1);
    hdrsBottomAxis.setYs(10);

    hdrsAxis.setHdrList(hdrAxisCk.List());
    hdrsBottomAxis.setHdrList(hdrAxisCk.List());
    hdrsLab.setHdrList(hdrAxisCk.List());

    if (ui->rbDirRev->isChecked()) {
        seisSct.setX1(sf->Nt());
        seisSct.setX2(-1);
        hdrsAxis.setX1(sf->Nt());
        hdrsAxis.setX2(-1);
        hdrsBottomAxis.setX1(sf->Nt());
        hdrsBottomAxis.setX2(-1);
    } else {
        seisSct.setX1(-1);
        seisSct.setX2(sf->Nt());
        hdrsAxis.setX1(-1);
        hdrsAxis.setX2(sf->Nt());
        hdrsBottomAxis.setX1(-1);
        hdrsBottomAxis.setX2(sf->Nt());
    }

    double tmin = sf->Tmin() + _dly_min / 1000.;
    double tmax = sf->Tmax() + _dly_max / 1000.;

    seisSct.setY1(tmin);
    seisSct.setY2(tmax); // !!!
    timeAxis.setY1(tmin);
    timeAxis.setY2(tmax); // !!!
    timeRightAxis.setY1(tmin);
    timeRightAxis.setY2(tmax);

    seisSct.setTrim(true);

    ArrangeSections();

    FillBinHdrGrid();
    FillHdrListGrids();
    FillHdrElstGrids();

    SetSearchControls(true);

    return 0;
}

void MainWindow::Clear()
{
    if (velocityDialog)
        velocityDialog->setSource(nullptr);
    seisScrl->clearSelectionRectangle();
    if (fkDialog) fkDialog->setSource(nullptr);
    if (frequencyDialog) frequencyDialog->setSource(nullptr);
    ui->seisFrame->setVisible(false);
    ui->InfoTxt->clear();
    ui->TxtHdrEdit->clear();
}

int MainWindow::allSectWidth()
{
    double w = 0;

    w = seisSct.WidthPix() + 1;

    return w;
}

void MainWindow::ArrangeSections()
{
    ui->seisFrame->setVisible(true);

    double xs = seisView.Xs();
    double ys = seisView.Ys();
    ClampZoom(xs, ys);
    if (xs != seisView.Xs()) {
        seisView.setXs(xs);
        hdrsView.setXs(xs);
        hdrsBottomView.setXs(xs);
    }
    if (ys != seisView.Ys()) {
        seisView.setYs(ys);
        timeView.setYs(ys);
        timeRightView.setYs(ys);
    }

    int hh = timeAxis.HeightView();
    int axisHeight = qMax(hh, seisScrl->viewport()->height());

    seisView.setFixedHeight(hh);
    timeRightView.setFixedHeight(axisHeight);
    timeView.setFixedHeight(axisHeight);

    int nh = hdrAxisCk.List().count();

    int ht = timeView.getGfx()->GetTextHeight();

    int rowGap =
        timeView.getGfx()->ScaleY(GfxStyle::HeaderLabelRowGap);
    int verticalPadding =
        timeView.getGfx()->ScaleY(GfxStyle::HeaderRowsBottomPadding);
    int h = nh * (ht + rowGap) + verticalPadding;

    hdrsScrl->setFixedHeight(h); //(nh+1)*13);
    hdrsBottomScrl->setFixedHeight(h);
    hdrsView.setFixedHeight(h);
    hdrsBottomView.setFixedHeight(h);
    hlabView.setFixedHeight(h); //(nh+1)*13);

    double x = 0;
    double w = 0;

    seisSct.setXo(x);
    hdrsAxis.setXo(x);
    hdrsBottomAxis.setXo(x);
    x += (seisSct.X2() - seisSct.X1());
    w += seisSct.WidthView() + GfxStyle::AxisLineWidthPixels;

    seisView.setFixedWidth(w);
    int axisWidth = qMax(static_cast<int>(w), seisScrl->viewport()->width());
    hdrsView.setFixedWidth(axisWidth);
    hdrsBottomView.setFixedWidth(axisWidth);

    timeLabel->refreshSize();
    Gfx *timeGfx = timeView.getGfx();
    int headerTextStart = hdrsLab.TextStartX();
    int timeLabelGap = timeGfx->ScaleX(GfxStyle::TimeLabelToAxisGap);
    int labelAndTicksWidth =
        qMax(timeAxis.RequiredWidth(), timeRightAxis.RequiredWidth());
    int timeAxisWidth = headerTextStart + timeLabel->rotatedTextWidth() +
                        timeLabelGap + labelAndTicksWidth;
    timeScrl->setFixedWidth(timeAxisWidth);
    timeRightScrl->setFixedWidth(timeAxisWidth);
    hlabView.setFixedWidth(timeAxisWidth);
    timeView.setFixedWidth(timeAxisWidth);
    timeRightView.setFixedWidth(timeAxisWidth);
    timeLabel->move(headerTextStart,
                    timeGfx->ScaleY(GfxStyle::TimeLabelTopOffset));
    timeLabel->raise();

    syncHorizontalAxisScrollBar(seisScrl->horizontalScrollBar()->minimum(),
                                seisScrl->horizontalScrollBar()->maximum());
    syncVerticalAxisScrollBar(seisScrl->verticalScrollBar()->minimum(),
                              seisScrl->verticalScrollBar()->maximum());

    QTimer::singleShot(0, this, SLOT(fitAxesToViewport()));
}

void MainWindow::fitAxesToViewport()
{
    if (!ui || !ui->seisFrame->isVisible())
        return;

    if (ui->seisFrame->layout())
        ui->seisFrame->layout()->activate();

    int axisHeight =
        qMax(timeAxis.HeightView(), seisScrl->viewport()->height());
    int axisWidth = qMax(static_cast<int>(seisSct.WidthView() + 1),
                         seisScrl->viewport()->width());

    timeView.setFixedHeight(axisHeight);
    timeRightView.setFixedHeight(axisHeight);
    hdrsView.setFixedWidth(axisWidth);
    hdrsBottomView.setFixedWidth(axisWidth);
    syncSpectrumSelectionRectangle();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    QTimer::singleShot(0, this, [this]() { updateCompactSeismicControls(); });
    if (ui && ui->seisFrame->isVisible())
        ArrangeSections();
}

void MainWindow::updateCompactSeismicControls()
{
    if (!ui || ui->frame->width() <= 0)
        return;

    QHBoxLayout *layout = qobject_cast<QHBoxLayout *>(ui->frame->layout());
    if (!layout)
        return;

    const int spacing = qMax(0, layout->spacing());
    const QMargins margins = layout->contentsMargins();
    const QList<QWidget *> allGroups = {
        ui->groupBox, ui->groupBox_2, ui->groupBox_15, ui->groupBox_3,
        ui->groupBox_4, ui->groupBox_13
    };
    for (QWidget *group : allGroups) {
        const bool wiggleControlsEnabled =
            ui->ckWiggle->isChecked() &&
            (group == ui->groupBox_2 || group == ui->groupBox_15);
        group->setVisible(
            wiggleControlsEnabled || (group != ui->groupBox_2 &&
                                      group != ui->groupBox_15));
    }

    const int availableWidth = ui->frame->width();
    const int fixedWidth = margins.left() + margins.right() +
                           ui->frame->frameWidth() * 2;
    const QList<QFrame *> separators = {
        ui->displayModeFillSeparator, ui->fillWiggleControlSeparator,
        ui->wiggleControlScaleSeparator, ui->scaleProcessingSeparator,
        ui->processingDirectionSeparator
    };
    const auto updateSeparators = [&allGroups, &separators]() {
        for (int i = 0; i < separators.size(); ++i) {
            bool hasVisibleGroupAfter = false;
            for (int j = i + 1; j < allGroups.size(); ++j) {
                if (!allGroups[j]->isHidden()) {
                    hasVisibleGroupAfter = true;
                    break;
                }
            }
            separators[i]->setVisible(!allGroups[i]->isHidden() &&
                                      hasVisibleGroupAfter);
        }
    };
    updateSeparators();

    const QList<QWidget *> collapseOrder = {
        ui->groupBox_13, ui->groupBox_2, ui->groupBox_4, ui->groupBox_15,
        ui->groupBox
    };

    const auto requiredWidth = [&allGroups, fixedWidth, spacing]() {
        int width = fixedWidth;
        int visibleCount = 0;
        for (QWidget *group : allGroups) {
            if (group->isHidden())
                continue;
            width += qMax(group->minimumWidth(),
                          group->minimumSizeHint().width());
            ++visibleCount;
        }
        if (visibleCount > 1)
            width += (spacing * 2 + 1) * (visibleCount - 1);
        return width;
    };

    for (QWidget *group : collapseOrder) {
        if (requiredWidth() <= availableWidth)
            break;
        group->hide();
    }
    updateSeparators();
}

void MainWindow::syncHorizontalAxisScrollBar(int minimum, int maximum)
{
    QScrollBar *source = seisScrl->horizontalScrollBar();
    QSignalBlocker blocker(horizontalAxisScrollBar);
    horizontalAxisScrollBar->setRange(minimum, maximum);
    horizontalAxisScrollBar->setPageStep(source->pageStep());
    horizontalAxisScrollBar->setSingleStep(source->singleStep());
    horizontalAxisScrollBar->setValue(source->value());
}

void MainWindow::syncVerticalAxisScrollBar(int minimum, int maximum)
{
    QScrollBar *source = seisScrl->verticalScrollBar();
    QSignalBlocker blocker(verticalAxisScrollBar);
    verticalAxisScrollBar->setRange(minimum, maximum);
    verticalAxisScrollBar->setPageStep(source->pageStep());
    verticalAxisScrollBar->setSingleStep(source->singleStep());
    verticalAxisScrollBar->setValue(source->value());
}

void MainWindow::ResetSrc()
{
    //    int n;
    if (seisSrc.Sfile())
        seisSrc.Sfile()->Reset();
}

void MainWindow::on_ckAgc_toggled(bool checked)
{
    if (checked && ui->ckNorm->isChecked())
        ui->ckNorm->setChecked(false);

    ResetSrc();
}

void MainWindow::on_ckNorm_toggled(bool checked)
{
    if (checked && ui->ckAgc->isChecked())
        ui->ckAgc->setChecked(false);

    ResetSrc();
}

void MainWindow::on_ckFilt_toggled(bool)
{
    ResetSrc();
}

void MainWindow::on_ckWiggle_toggled(bool checked)
{
    updateDisplayMode();
}

void MainWindow::on_ckGray_toggled(bool checked)
{
    updateDisplayMode();
}

void MainWindow::on_ckColor_toggled(bool checked)
{
    updateDisplayMode();
}

void MainWindow::updateDisplayMode()
{
    if (ui->ckGray->isChecked() && ui->ckColor->isChecked()) {
        CustomCheckBox *otherCheck = sender() == ui->ckGray ? ui->ckColor
                                                            : ui->ckGray;
        QSignalBlocker blocker(otherCheck);
        otherCheck->setChecked(false);
    }

    if (!ui->ckWiggle->isChecked() && !ui->ckGray->isChecked() &&
        !ui->ckColor->isChecked()) {
        CustomCheckBox *changedCheck = qobject_cast<CustomCheckBox *>(sender());
        if (changedCheck == ui->ckWiggle || changedCheck == ui->ckGray ||
            changedCheck == ui->ckColor) {
            QSignalBlocker blocker(changedCheck);
            changedCheck->setChecked(true);
        }
    }

    const bool showWiggle = ui->ckWiggle->isChecked();
    const bool showGray = ui->ckGray->isChecked();
    const bool showColor = ui->ckColor->isChecked();

    colorMapMode = showColor;
    seisSct.setDispWig(showWiggle);
    ui->groupBox_2->setVisible(showWiggle);
    ui->groupBox_15->setVisible(showWiggle);
    updateCompactSeismicControls();

    seisSct.setDispCol(showGray || showColor);

    if (showColor) {
        seisSct.setPal(AxisDialog::colorMapPalette(
            AxisDlg.colorMapIndex, AxisDlg.colorMapReversed));
    } else {
        seisSct.setPal(AxisDialog::positiveGrayPalette());
    }
}

void MainWindow::on_rbNon_toggled(bool checked)
{
    if (checked)
        seisSct.setWFill(0);
}

void MainWindow::on_rbPos_toggled(bool checked)
{
    if (checked)
        seisSct.setWFill(1);
}

void MainWindow::on_rbNeg_toggled(bool checked)
{
    if (checked)
        seisSct.setWFill(-1);
}

void MainWindow::on_edSwingRange_valueChanged(int range)
{
    seisSct.setWiggleRange(range);
}

void MainWindow::on_edTraceThinning_valueChanged(int thinning)
{
    seisSct.setTraceThinning(thinning);
}

void MainWindow::FillEdits()
{
    ui->edTr->setText(Tprintf("%g", 10 / seisView.Xs()));
    ui->edTm->setText(Tprintf("%g", seisView.Ys()));
    ui->edGn->setText(Tprintf("%g", seisSct.Gw()));
}

void MainWindow::FillControls()
{
    ui->ckWiggle->setChecked(seisSct.DispWig());
    ui->ckColor->setChecked(seisSct.DispCol());

    if (seisSct.DispCol()) {
        if (colorMapMode) {
            ui->ckGray->setChecked(false);
            ui->ckColor->setChecked(true);
        } else {
            ui->ckGray->setChecked(true);
            ui->ckColor->setChecked(false);
        }
    } else {
        ui->ckGray->setChecked(false);
        ui->ckColor->setChecked(false);
    }

    int v = seisSct.WFill();

    ui->rbNeg->setChecked((v == -1));
    ui->rbNon->setChecked((v == 0));
    ui->rbPos->setChecked((v == 1));

    ui->edSwingRange->setValue(seisSct.WiggleRange());
    ui->edTraceThinning->setValue(qMax(1, seisSct.TraceThinning()));

    ui->ckTimLines->setChecked(seisSct.Tl());
}

void MainWindow::GetRegInfo()
{
    QSettings settings("WW", "SeiSeeMp");

    AxisDlg.fontSize = qBound(
        1, settings.value("AxisFontSize", GfxStyle::LabelFontPointSize).toInt(),
        72);
    applyAxisFontSize(AxisDlg.fontSize);

    restoreGeometry(settings.value("mainWindowGeometry").toByteArray());
    restoreState(settings.value("mainWindowState").toByteArray());

    QString dir = settings.value("DataDir").toString();
    ChangeDataDir(dir);

    txtHdrDir = settings.value("TxtHdrDir").toString();
    savDir = settings.value("SaveDir").toString();

    int color_mode = settings.value("DispCol", 2).toInt(); //默认是彩色模式
    AxisDlg.colorMapIndex = 0;
    QString savedColorMapName = settings.value("ColorMapName").toString();
    bool reverseSavedColorMap = false;
    if (savedColorMapName == "Red-White-Blue")
        savedColorMapName = "RWB";
    else if (savedColorMapName == "Gray" ||
             savedColorMapName == "Positive Gray")
        savedColorMapName = "Grey";
    else if (savedColorMapName == "Blue-White-Red") {
        savedColorMapName = "RWB";
        reverseSavedColorMap = true;
    } else if (savedColorMapName == "Red-White-Black") {
        savedColorMapName = "Black-White-Red";
        reverseSavedColorMap = true;
    } else if (savedColorMapName == "blkwhitrd")
        savedColorMapName = "Red-White-Black (SU)";
    else if (savedColorMapName == "Black-White-Red (SU)")
        savedColorMapName = "Red-White-Black (SU)";
    const int savedColorMapIndex =
        AxisDialog::colorMapNames().indexOf(savedColorMapName);
    if (savedColorMapIndex >= 0) {
        AxisDlg.colorMapIndex = savedColorMapIndex;
    } else if (!settings.contains("ColorMapName")) {
        const int oldColorMapIndex = settings.value("ColorMap", 0).toInt();
        if (oldColorMapIndex == 0)
            AxisDlg.colorMapIndex = 0;
        else if (oldColorMapIndex == 1)
            AxisDlg.colorMapIndex = 1;
        else {
            const int oldToNewColorMap[] = {
                0, 1, 1, 9, 10, 10, 11, 0, 12
            };
            if (oldColorMapIndex >= 0 &&
                oldColorMapIndex <
                    static_cast<int>(sizeof(oldToNewColorMap) /
                                     sizeof(oldToNewColorMap[0]))) {
                AxisDlg.colorMapIndex = oldToNewColorMap[oldColorMapIndex];
                reverseSavedColorMap =
                    oldColorMapIndex == 5 || oldColorMapIndex == 7;
            }
        }
    }
    AxisDlg.colorMapReversed =
        settings.value("ColorMapReversed", false).toBool() ^
        reverseSavedColorMap;
    colorMapMode = color_mode == 2;
    bool wigle_mode = settings.value("DispWig", false).toBool();

    if (color_mode) {
        seisSct.setDispCol(true);

        if (color_mode == 1)
            seisSct.setPal(AxisDialog::positiveGrayPalette());
        else
            seisSct.setPal(
                AxisDialog::colorMapPalette(AxisDlg.colorMapIndex,
                                            AxisDlg.colorMapReversed));
    } else {
        if (!wigle_mode) {
            seisSct.setDispCol(true);
            seisSct.setPal(AxisDialog::positiveGrayPalette());
        } else {
            seisSct.setDispCol(false);
        }
    }

    seisSct.setDispWig(wigle_mode);

    seisSct.setWFill(settings.value("WFill", 1).toInt());

    seisSct.setGc(settings.value("Gc", 1).toDouble());
    seisSct.setGw(settings.value("Gw", 1).toDouble());
    seisSct.setWiggleRange(settings.value("WiggleRange", 10).toInt());
    seisSct.setTraceThinning(settings.value("TraceThinning", 1).toInt());

    ui->ckFilt->setChecked(settings.value("Filt", false).toBool());
    ui->ckAgc->setChecked(settings.value("Agc", false).toBool());
    ui->ckNorm->setChecked(settings.value("Norm", true).toBool());

    if (ui->ckNorm->isChecked() && ui->ckAgc->isChecked())
        ui->ckAgc->setChecked(false);

    ui->rbDirRev->setChecked(settings.value("Rev", false).toBool());

    ui->ckDly->setChecked(settings.value("Dly", false).toBool());

    _f1 = settings.value("F1", 10).toInt();
    _f2 = settings.value("F2", 20).toInt();
    _f3 = settings.value("F3", 500).toInt();
    _f4 = settings.value("F4", 1000).toInt();

    _agcw = settings.value("AgcW", 1000).toInt();
    const int savedAgcType = settings.value("AgcType", 0).toInt();
    _agcType = qBound(0, savedAgcType, 1);

    const int savedSeismicDpi = settings.value("SeismicDpi", 300).toInt();
    m_exportDpi =
        savedSeismicDpi == 400 || savedSeismicDpi == 600
            ? savedSeismicDpi
            : 300;
    for (QAction *action : ui->menu_Export_DPI->actions())
        action->setChecked(action->data().toInt() == m_exportDpi);

    double xs = settings.value("Xs", 1.0).toDouble();
    double ys = settings.value("Ys", 1.0).toDouble();

    const char *h[2] = {"SgyHdrsTab", "CstHdrsTab"};

    QString ck;
    QStringList hlist;

    int i, n;

    for (n = 0; n < 2; n++) {
        hdrListCk.setListIdx(n + 1);

        int size = settings.beginReadArray(h[n]);

        for (i = 0; i < size; i++) {
            settings.setArrayIndex(i);
            ck = settings.value("ck").toString();
            hdrListCk.set(ck);
        }

        settings.endArray();
    }

    const char *a[2] = {"SgyHdrsAx", "CstHdrsAx"};

    for (n = 0; n < 2; n++) {
        hlist.clear();
        hdrAxisCk.setListIdx(n + 1);

        int size = settings.beginReadArray(a[n]);

        for (i = 0; i < size; i++) {
            settings.setArrayIndex(i);
            ck = settings.value("ck").toString();
            hlist.append(ck);
        }

        if (hlist.count() == 0) {
            hlist.append("Trace");
        }

        hdrAxisCk.setList(hlist);

        settings.endArray();
    }

    const char *f[2] = {"SgyHdrsDef", "CstHdrsDef"};

    for (n = 0; n < 2; n++) {
        int size = settings.beginReadArray(f[n]);

        TrHdrDefList *List = TraceHdrsSet.List(n + 1);

        for (i = 0; i < size; i++) {
            TrHdrDef hdr;

            settings.setArrayIndex(i);

            QString estr = settings.value("expr").toString().trimmed();

            hdr.name = settings.value("name").toString();
            hdr.desc = settings.value("desc").toString();
            hdr.frmt = settings.value("frmt").toInt();
            hdr.pos = settings.value("pos").toInt();
            hdr.edit = 2;

            if (estr != "") {
                hdr.expr.setExprString(estr);
            }

            List->add(hdr);
        }

        settings.endArray();
    }

    seisView.setXs(xs);
    seisView.setYs(ys);
    hdrsView.setXs(xs);
    hdrsBottomView.setXs(xs);
    timeView.setYs(ys);
    timeRightView.setYs(ys);

    double ti = settings.value("Ti", "0.1").toDouble();
    bool tl = settings.value("Tl", "false").toBool();
    AxisDlg.timeUnit = qBound(0, settings.value("TimeUnit", 0).toInt(), 1);
    AxisDlg.showTimeUnit = settings.value("ShowTimeUnit", false).toBool();

    timeAxis.setTi(ti);
    timeRightAxis.setTi(ti);
    seisSct.setTi(ti);
    seisSct.setTl(tl);
    applyTimeAxisDisplaySettings();

    ArrangeSections();

    FillEdits();
    FillControls();
}

void MainWindow::SaveRegInfo()
{
    QSettings settings("WW", "SeiSeeMp");
    settings.setValue("mainWindowGeometry", saveGeometry());
    settings.setValue("mainWindowState", saveState());
    settings.setValue("AxisFontSize", AxisDlg.fontSize);
    settings.setValue("ColorMap", AxisDlg.colorMapIndex);
    settings.setValue("ColorMapName",
                      AxisDialog::colorMapNames().value(
                          AxisDlg.colorMapIndex));
    settings.setValue("ColorMapReversed", AxisDlg.colorMapReversed);

    settings.setValue("DataDir", curDir);
    settings.setValue("SaveDir", savDir);
    settings.setValue("TxtHdrDir", txtHdrDir);

    if (seisSct.DispCol()) {
        if (colorMapMode)
            settings.setValue("DispCol", 2);
        else
            settings.setValue("DispCol", 1);
    } else {
        settings.setValue("DispCol", 0);
    }

    settings.setValue("DispWig", seisSct.DispWig());

    settings.setValue("WFill", seisSct.WFill());

    settings.setValue("Gc", seisSct.Gc());
    settings.setValue("Gw", seisSct.Gw());
    settings.setValue("WiggleRange", seisSct.WiggleRange());
    settings.setValue("TraceThinning", seisSct.TraceThinning());

    settings.setValue("Filt", ui->ckFilt->isChecked());
    settings.setValue("Agc", ui->ckAgc->isChecked());
    settings.setValue("Norm", ui->ckNorm->isChecked());

    settings.setValue("Rev", ui->rbDirRev->isChecked());

    settings.setValue("Dly", ui->ckDly->isChecked());

    settings.setValue("F1", _f1);
    settings.setValue("F2", _f2);
    settings.setValue("F3", _f3);
    settings.setValue("F4", _f4);

    settings.setValue("AgcW", _agcw);
    settings.setValue("AgcType", _agcType);
    settings.setValue("SeismicDpi", m_exportDpi);

    settings.setValue("Xs", seisView.Xs());
    settings.setValue("Ys", seisView.Ys());

    QStringList Cks;
    int i, n;

    const char *h[2] = {"SgyHdrsTab", "CstHdrsTab"};

    for (n = 0; n < 2; n++) {
        hdrListCk.setListIdx(n + 1);
        Cks = hdrListCk.List();

        settings.remove(h[n]);
        settings.beginWriteArray(h[n]);

        for (i = 0; i < Cks.size(); i++) {
            QString ck = Cks[i];
            settings.setArrayIndex(i);
            settings.setValue("ck", ck);
        }

        settings.endArray();
    }

    const char *a[2] = {"SgyHdrsAx", "CstHdrsAx"};

    for (n = 0; n < 2; n++) {
        hdrAxisCk.setListIdx(n + 1);
        Cks = hdrAxisCk.List();

        settings.remove(a[n]);
        settings.beginWriteArray(a[n]);

        for (i = 0; i < Cks.size(); i++) {
            QString ck = Cks[i];
            settings.setArrayIndex(i);
            settings.setValue("ck", ck);
        }

        settings.endArray();
    }

    const char *f[2] = {"SgyHdrsDef", "CstHdrsDef"};

    for (n = 0; n < 2; n++) {
        TrHdrDefList *List = TraceHdrsSet.List(n + 1);
        //      int l = List->count();
        int j;

        settings.remove(f[n]);
        settings.beginWriteArray(f[n]);

        for (i = j = 0; i < List->count(); i++) {
            TrHdrDef *hdr = List->item(i);

            if (hdr->edit) {
                settings.setArrayIndex(j++);
                settings.setValue("name", hdr->name);
                settings.setValue("desc", hdr->desc);
                settings.setValue("frmt", hdr->frmt);
                settings.setValue("pos", hdr->pos);
                settings.setValue("expr", hdr->expr.ExprString());
            }
        }

        settings.endArray();
    }

    settings.setValue("Ti", timeAxis.Ti());
    settings.setValue("Tl", seisSct.Tl());
    settings.setValue("TimeUnit", AxisDlg.timeUnit);
    settings.setValue("ShowTimeUnit", AxisDlg.showTimeUnit);
}

void MainWindow::on_zoomAllBtn_pressed()
{
    double ws = seisScrl->width() - 2;
    double wv = allSectWidth();
    double hs = seisScrl->height() - 2;
    double hv = timeAxis.HeightPix();

    if (wv == 0)
        return;
    if (hv == 0)
        return;

    double xs = ws / wv;
    double ys = hs / hv;

    SetZoom(xs, ys, 0, 0);
}

void MainWindow::on_zoomVallBtn_pressed()
{
    double xs, ys;
    int xo, yo;

    GetZoom(xs, ys, xo, yo);

    double hs = seisScrl->viewport()->height() - 2;
    double hv = timeAxis.HeightPix();

    if (hv == 0)
        return;

    ys = hs / hv;

    SetZoom(xs, ys, xo, 0);
}

void MainWindow::on_zoomHallBtn_pressed()
{
    double xs, ys;
    int xo, yo;

    GetZoom(xs, ys, xo, yo);

    double ws = seisScrl->viewport()->width() - 2;
    double wv = allSectWidth();

    if (wv == 0)
        return;

    xs = ws / wv;

    SetZoom(xs, ys, 0, yo);
}

void MainWindow::GetZoom(double &xs, double &ys, int &xo, int &yo)
{
    xs = seisView.Xs();
    ys = seisView.Ys();

    xo = seisScrl->horizontalScrollBar()->value();
    yo = seisScrl->verticalScrollBar()->value();
}

void MainWindow::ClampZoom(double &xs, double &ys)
{
    const auto clampScale = [](double scale, double baseSize) {
        if (std::isnan(scale) || scale <= 0)
            scale = 1;
        if (!std::isfinite(baseSize) || baseSize <= 0)
            return scale;

        const double minScale = 1.0 / baseSize;
        const double maxScale =
            static_cast<double>(QWIDGETSIZE_MAX - 2) / baseSize;
        return qBound(minScale, scale, maxScale);
    };

    xs = clampScale(xs, seisSct.WidthPix());
    ys = clampScale(ys, timeAxis.HeightPix());
}

void MainWindow::SetZoom(double xs, double ys, int xo, int yo, bool push)
{
    if (seisScrl->isSelectionMode()) return;
    double xsp, ysp;
    int xop, yop;

    GetZoom(xsp, ysp, xop, yop);

    if (xs == 0) {
        xs = xsp;
        xo = xop;
    }

    if (ys == 0) {
        ys = ysp;
        yo = yop;
    }

    ClampZoom(xs, ys);

    if (push)
        zstack.push(zdata(xsp, ysp, xop, yop));

    seisView.setXs(xs);
    seisView.setYs(ys);
    hdrsView.setXs(xs);
    hdrsBottomView.setXs(xs);
    timeView.setYs(ys);
    timeRightView.setYs(ys);

    ArrangeSections();

    xo = qBound(seisScrl->horizontalScrollBar()->minimum(), xo,
                seisScrl->horizontalScrollBar()->maximum());
    yo = qBound(seisScrl->verticalScrollBar()->minimum(), yo,
                seisScrl->verticalScrollBar()->maximum());
    seisScrl->setHscroll(xo);
    seisScrl->setVscroll(yo);

    xo = seisScrl->Hscroll();
    yo = seisScrl->Vscroll();

    hdrsScrl->setHscroll(xo);
    hdrsBottomScrl->setHscroll(xo);
    timeScrl->setVscroll(yo);
    timeRightScrl->setVscroll(yo);

    FillEdits();
}

void MainWindow::on_edTr_editingFinished()
{
    double xs, ys;
    int xo, yo;
    bool ok;

    GetZoom(xs, ys, xo, yo);

    QString txt = ui->edTr->text();

    xs = txt.toFloat(&ok);
    if (!ok)
        return;

    xs = 10 / xs;

    SetZoomC(xs, ys, 0, 0);
}

void MainWindow::on_edTm_editingFinished()
{
    double xs, ys;
    int xo, yo;
    bool ok;

    GetZoom(xs, ys, xo, yo);

    QString txt = ui->edTm->text();

    ys = txt.toFloat(&ok);
    if (!ok)
        return;

    SetZoomC(xs, ys, 0, 0);
}

void MainWindow::on_edGn_editingFinished()
{
    bool ok;
    double g;

    g = ui->edGn->text().toFloat(&ok);
    if (!ok)
        return;

    seisSct.setGc(g);
    seisSct.setGw(g);

    FillEdits();
}

void MainWindow::on_zoomPreBtn_pressed()
{
    zdata z;

    if (zstack.isEmpty())
        return;

    z = zstack.pop();

    SetZoom(z.xs, z.ys, z.xo, z.yo, false);
}

void MainWindow::on_zoomOutBtn_pressed()
{
    double xs, ys;
    int xo, yo;

    GetZoom(xs, ys, xo, yo);

    SetZoomC(xs / 1.5, ys / 1.5, 0, 0);
}

void MainWindow::on_zoomInBtn_pressed()
{
    double xs, ys;
    int xo, yo;

    GetZoom(xs, ys, xo, yo);

    SetZoomC(xs * 1.5, ys * 1.5, 0, 0);
}

void MainWindow::on_selDirBtn_pressed()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "Open Folder", curDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);

    if (dir == "")
        return;
    ChangeDataDir(dir);
}

void MainWindow::on_opFileBtn_pressed()
{
    on_actionOpen_File_triggered();
}


void MainWindow::on_refreshBtn_pressed()
{
    int row = dirGrid.curRow();

    if (row >= 0) {
        QString name = dirGrid.Cell(row, 0);
        int tag = dirGrid.Tag(row, 0);
        //      int       frm  = dirGrid.Tag (row,1);

        if (name == "." || tag == 3) {
            ScanLtod();
            find = name;
        } else {
            ChangeDataDir(curDir, name);
        }
    }
}

void MainWindow::on_goBackBtn_clicked()
{
    if (m_directoryHistory.isEmpty())
        return;

    const QString previousDirectory = m_directoryHistory.pop();
    ChangeDataDir(previousDirectory, QString(), false);
}

void MainWindow::on_procParmBtn_pressed()
{
    ProcParmDlg.f1 = _f1;
    ProcParmDlg.f2 = _f2;
    ProcParmDlg.f3 = _f3;
    ProcParmDlg.f4 = _f4;
    ProcParmDlg.agcw = _agcw;
    ProcParmDlg.agcType = _agcType;
    ProcParmDlg.agc = ui->ckAgc->isChecked();
    ProcParmDlg.norm = ui->ckNorm->isChecked();
    ProcParmDlg.filt = ui->ckFilt->isChecked();

    ProcParmDlg.show();
}

void MainWindow::procParmEvent()
{
    _f1 = ProcParmDlg.f1;
    _f2 = ProcParmDlg.f2;
    _f3 = ProcParmDlg.f3;
    _f4 = ProcParmDlg.f4;
    _agcw = ProcParmDlg.agcw;
    _agcType = ProcParmDlg.agcType;

    ui->ckAgc->setChecked(ProcParmDlg.agc);
    ui->ckNorm->setChecked(ProcParmDlg.norm);
    ui->ckFilt->setChecked(ProcParmDlg.filt);

    ResetSrc();
}

/*

bool  MainWindow::event(QEvent *evt)
{
    if (evt->type() == QEvent::User+1)
    {
        return true;
    }
    else if (evt->type() == QEvent::User+2)
    {
        DirScanEvent* e = (DirScanEvent*)evt;

        if(e->pers>=0)
        {
            ShowProgress("Scanning Directory...",e->pers);
        }
        else if(e->pers == -1)
        {
            FillDirGrid(WorkThread->dlist);
            ShowProgress("",0);
        }
        else if(e->pers == -2)
        {
            ShowProgress("",0);
        }

        return true;
    }
    else if (evt->type() == QEvent::User+3)
    {
        LtdScanEvent* e = (LtdScanEvent*)evt;

        if(e->pers>=0)
        {
            ShowProgress("Scanning LTOD image...",e->pers);
        }
        else if(e->pers == -1)
        {
            FillDirGrid(WorkThread->dlist);
            ShowProgress("",0);
        }
        else if(e->pers == -2)
        {
            ShowProgress("",0);
        }

        return true;
    }
    return QMainWindow::event(evt);
}
*/

void MainWindow::on_zoomWinBtn_pressed()
{
    seisScrl->setZoomW(1);
}

void MainWindow::on_actionOpen_Directory_triggered()
{
    on_selDirBtn_pressed();
}

void MainWindow::on_actionAbout_triggered()
{
    AboutDlg.show();
}

void MainWindow::on_TrSlider_valueChanged(int p)
{
    double r;

    if (p > 0) {
        r = 1 + p / 100.;
        SetZoomC(xss * r, yss, 0, 0);
    } else {
        r = 1 - p / 100.;
        SetZoomC(xss / r, yss, 0, 0);
    }
}

void MainWindow::on_TrSlider_sliderReleased()
{
    int xo, yo;
    GetZoom(xss, yss, xo, yo);
    ui->TrSlider->setValue(0);
}

void MainWindow::on_TrSlider_sliderPressed()
{
    int xo, yo;

    GetZoom(xss, yss, xo, yo);
}

void MainWindow::on_TmSlider_sliderPressed()
{
    int xo, yo;

    GetZoom(xss, yss, xo, yo);
}

void MainWindow::on_TmSlider_sliderReleased()
{
    int xo, yo;
    GetZoom(xss, yss, xo, yo);
    ui->TmSlider->setValue(0);
}

void MainWindow::on_TmSlider_valueChanged(int p)
{
    double r;

    if (p > 0) {
        r = 1 + p / 100.;
        SetZoomC(xss, yss * r, 0, 0);
    } else {
        r = 1 - p / 100.;
        SetZoomC(xss, yss / r, 0, 0);
    }
}

void MainWindow::on_GnSlider_sliderPressed()
{
    gss = seisSct.Gw();
}

void MainWindow::on_GnSlider_sliderReleased()
{
    gss = seisSct.Gw();
    ui->GnSlider->setValue(0);
}

void MainWindow::on_GnSlider_valueChanged(int p)
{
    double r;

    if (p > 0) {
        r = 1 + p / 100.;
        seisSct.setGc(gss * r);
        seisSct.setGw(gss * r);
    } else {
        r = 1 - p / 100.;
        seisSct.setGc(gss / r);
        seisSct.setGw(gss / r);
    }
    FillEdits();
}

void MainWindow::on_TxtHdrEdit_cursorPositionChanged()
{
    QTextCursor cursor = ui->TxtHdrEdit->textCursor();

    int col = cursor.columnNumber() + 1;
    int row = cursor.blockNumber() + 1;

    ui->txtCol->setText(QString("Col=%1").arg(col));
    ui->txtRow->setText(QString("Row=%1").arg(row));
}

void MainWindow::on_axisBtn_pressed()
{
    AxisDlg.ckList = &hdrAxisCk;
    AxisDlg.dT = timeAxis.Ti();
    AxisDlg.tL = seisSct.Tl();

    AxisDlg.show();
}

void MainWindow::on_clearTraceHighlightBtn_pressed()
{
    seisSct.setSelTr(-1);
}

void MainWindow::on_actionBatch_Screenshots_triggered()
{
    if (m_exportInProgress || m_batchScreenshotRunning) {
        showScreenshotToast(this, tr("Export in progress"),
                            tr("Wait for the current image export to finish."),
                            ToastPreset::INFORMATION);
        return;
    }

    const QString directory = QDir(curDir).absolutePath();
    QStringList comparePaths;
    for (const ComparisonFile &file : comparisonFiles)
        comparePaths.append(file.path);
    SeisFile *file = seisSrc.Sfile();
    const QString currentFile = file && file->Active() ? curFileName : QString();
    BatchScreenshotDialog dialog(directory, BatchScreenshotDialog::folderFiles(directory),
                                 comparePaths, currentFile, m_batchScreenshotSettings, this);
    connect(&dialog, &BatchScreenshotDialog::exportRequested, this,
            [this, &dialog](const QStringList &paths, const BatchScreenshotOptions &options) {
                dialog.setExportStatus(runBatchScreenshots(paths, options, &dialog));
                SeisFile *current = seisSrc.Sfile();
                if (current && current->Active())
                    dialog.setCurrentFile(curFileName);
            });
    if (dialog.exec() == QDialog::Accepted) {
        m_batchScreenshotSettings = dialog.settings();
        ui->captureBtn->setToolTip(m_batchScreenshotSettings.enabled
            ? tr("Capture batch screenshots (%1 files)").arg(m_batchScreenshotSettings.files.size())
            : tr("Capture screenshot"));
    }
}

QString MainWindow::runBatchScreenshots(const QStringList &paths,
                                       BatchScreenshotOptions options,
                                       QWidget *parent)
{
    if (m_exportInProgress || m_batchScreenshotRunning)
        return tr("Wait for the current image export to finish.");

    const QString title = tr("Exporting Screenshots");
    if (paths.isEmpty() || !QFileInfo(options.directory).isDir()) {
        const QString error = tr("Check the selected files and output folder in Batch Screenshots.");
        QMessageBox::warning(parent, title, error);
        return error;
    }

    const QScopedValueRollback<bool> running(m_batchScreenshotRunning, true);
    options.timestamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
    QProgressDialog progress(tr("Preparing screenshots…"), tr("Cancel"),
                             0, paths.size(), parent);
    progress.setObjectName("batchScreenshotProgress");
    progress.setWindowTitle(title);
    progress.setWindowModality(Qt::WindowModal);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    progress.setMinimumDuration(0);

    QEventLoop loop;
    int index = 0;
    int saved = 0;
    QStringList errors;
    bool cancelled = false;
    connect(&progress, &QProgressDialog::canceled, this, [&]() {
        cancelled = true;
        if (m_exportCancelFlag)
            m_exportCancelFlag->store(true);
    });

    std::function<void()> next = [&]() {
        if (cancelled || index == paths.size()) {
            loop.quit();
            return;
        }
        const QString &path = paths.at(index);
        progress.setLabelText(tr("Exporting %1 of %2 · %3")
                                  .arg(index + 1).arg(paths.size())
                                  .arg(QFileInfo(path).fileName()));
        captureBatchScreenshot(path, options, [&](bool itemCancelled, const QString &error) {
            if (itemCancelled) {
                cancelled = true;
            } else {
                if (error.isEmpty())
                    ++saved;
                else
                    errors.append(tr("%1 — %2").arg(QDir::toNativeSeparators(paths.at(index)), error));
                ++index;
                if (!cancelled)
                    progress.setValue(index);
            }
            QTimer::singleShot(0, &progress, next);
        });
    };
    progress.setValue(0);
    progress.show();
    QTimer::singleShot(0, &progress, next);
    loop.exec();
    progress.hide();

    QString summary = tr("Saved %1 of %2 images to %3.")
                          .arg(saved).arg(paths.size())
                          .arg(QDir::toNativeSeparators(options.directory));
    if (cancelled)
        summary = tr("Cancelled. %1").arg(summary);
    if (!errors.isEmpty()) {
        QMessageBox report(QMessageBox::Warning, title,
                           tr("%1 file(s) failed to export. %2").arg(errors.size()).arg(summary),
                           QMessageBox::Ok, parent);
        report.setTextFormat(Qt::PlainText);
        report.setDetailedText(errors.join('\n'));
        report.exec();
    } else if (parent == this) {
        showScreenshotToast(this,
                            cancelled ? tr("Export cancelled") : tr("Export complete"),
                            summary, cancelled ? ToastPreset::INFORMATION : ToastPreset::SUCCESS);
    }
    return summary;
}

void MainWindow::captureBatchScreenshot(
    const QString &path, const BatchScreenshotOptions &options,
    const std::function<void(bool, const QString &)> &finished)
{
    SeisFile *original = seisSrc.Sfile();
    bool useCurrent = original && original->Active() &&
                      normalizedComparisonPath(path) == normalizedComparisonPath(curFileName);
    std::unique_ptr<SeisFile> input;
    if (!useCurrent) {
        const int type = BatchScreenshotDialog::fileType(path);
        switch (type) {
        case 1: input.reset(new SgyFile); break;
        case 2: input.reset(new SuFile); break;
        case 3: input.reset(new CstFile); break;
        default:
            finished(false, tr("Could not identify a readable seismic file."));
            return;
        }
        input->setFname(path);
        input->setActive(true);
        if (!input->Active() || input->Nt() < 1 || input->Ns() < 1 || input->Si() <= 0) {
            finished(false, tr("Could not open the seismic data."));
            return;
        }

        if (!original || !original->Active()) {
            input.reset();
            curFileName = path;
            OpenSeisFile(type, false);
            original = seisSrc.Sfile();
            useCurrent = true;
            fitAxesToViewport();
        } else {
            input->setDly(ui->ckDly->isChecked());
            connect(input.get(), &SeisFile::execProc, this, &MainWindow::execProc,
                    Qt::DirectConnection);
            seisSrc.setSfile(input.get());
        }
    }

    QImage image;
    SeisSectionCaptureSnapshot snapshot;
    const QString error = prepareScreenshot(options.dpi, image, snapshot);
    double firstTrace = 0, lastTrace = 0, firstTime = 0, lastTime = 0;
    if (error.isEmpty()) {
        const QRect &area = snapshot.visibleRect;
        firstTrace = seisSrc.Tx(seisSct.pix2x(area.left()));
        lastTrace = seisSrc.Tx(seisSct.pix2x(area.right()));
        firstTime = seisSct.pix2y(area.top());
        lastTime = seisSct.pix2y(area.bottom());
    }
    if (!useCurrent) {
        seisSrc.setSfile(original);
        snapshot.selectedTrace = -1;
    }
    if (!error.isEmpty()) {
        finished(false, error);
        return;
    }

    using Fields = BatchScreenshotOptions;
    const auto fields = options.nameFields;
    QStringList parts = {QFileInfo(path).completeBaseName()};
    if (fields.testFlag(Fields::ViewRange)) {
        parts.append(QString("tr%1-%2_t%3-%4ms")
                         .arg(qRound(qMin(firstTrace, lastTrace)) + 1)
                         .arg(qRound(qMax(firstTrace, lastTrace)) + 1)
                         .arg(QString::number(qMin(firstTime, lastTime) * 1000, 'g', 8))
                         .arg(QString::number(qMax(firstTime, lastTime) * 1000, 'g', 8)));
    }
    if (fields.testFlag(Fields::Filter)) {
        parts.append(ui->ckFilt->isChecked()
                         ? QString("filt_%1_%2_%3_%4Hz").arg(_f1).arg(_f2).arg(_f3).arg(_f4)
                         : QString("filt_off"));
    }
    if (fields.testFlag(Fields::Display)) {
        if (ui->ckWiggle->isChecked()) {
            if (ui->rbNon->isChecked())
                parts.append("wiggle_non");
            else if (ui->rbNeg->isChecked())
                parts.append("wiggle_neg");
            else
                parts.append("wiggle");
        }
        if (ui->ckGray->isChecked())
            parts.append("gray");
        if (ui->ckColor->isChecked())
            parts.append("color");
    }
    if (fields.testFlag(Fields::Gain))
        parts.append(ui->ckAgc->isChecked() ? QString("agc_%1ms").arg(_agcw) : "agc_off");
    if (fields.testFlag(Fields::Normalize))
        parts.append(ui->ckNorm->isChecked() ? "norm" : "norm_off");
    if (fields.testFlag(Fields::Delay))
        parts.append(ui->ckDly->isChecked() ? "dly" : "dly_off");
    if (fields.testFlag(Fields::TimeLines))
        parts.append(ui->ckTimLines->isChecked() ? "timeline" : "timeline_off");
    if (fields.testFlag(Fields::Timestamp))
        parts.append(options.timestamp);
    if (fields.testFlag(Fields::Dpi))
        parts.append(QString("%1dpi").arg(options.dpi));

    const QString outputPath = uniqueScreenshotPath(
        options.directory, parts.join('_') + '.' + QString::fromLatin1(options.format));
    startScreenshotExport(image, snapshot, outputPath, options.format, useCurrent, finished);
}

void MainWindow::startScreenshotExport(
    const QImage &image, const SeisSectionCaptureSnapshot &snapshot,
    const QString &path, const QByteArray &format, bool includeOverlays,
    const std::function<void(bool, const QString &)> &finished)
{
    m_exportThread = new QThread(this);
    m_exportCancelFlag = std::make_shared<std::atomic<bool>>(false);
    const QRect selectionRect = includeOverlays
                                    ? seisScrl->selectionRectangle(ui->seisFrame)
                                    : QRect();
    auto *worker = new ImageExportWorker(image, snapshot, path, selectionRect,
                                        seisScrl->selectionColor(), format,
                                        m_exportCancelFlag);
    if (includeOverlays && velocityDialog && velocityDialog->hasCurves()) {
        QPicture overlay;
        QPainter painter(&overlay);
        painter.scale(snapshot.captureScaleX, snapshot.captureScaleY);
        painter.translate(seisView.mapTo(ui->seisFrame, QPoint()));
        paintVelocityOverlay(painter);
        painter.end();
        worker->setOverlay(overlay);
    }
    worker->moveToThread(m_exportThread);

    connect(m_exportThread, &QThread::started, worker, &ImageExportWorker::process);
    connect(worker, &ImageExportWorker::finished, m_exportThread, &QThread::quit,
            Qt::DirectConnection);
    connect(m_exportThread, &QThread::finished, worker, &QObject::deleteLater);
    connect(m_exportThread, &QThread::finished, m_exportThread, &QObject::deleteLater);
    if (m_exportInProgress) {
        connect(worker, &ImageExportWorker::exportProgress,
                m_exportStatus, &QLabel::setText);
    }
    m_exportWorkerCanceled = false;
    m_exportWorkerError.clear();
    connect(worker, &ImageExportWorker::exportFinished, this,
            [this](bool canceled, bool succeeded, const QString &error) {
                m_exportWorkerCanceled = canceled;
                m_exportWorkerError = succeeded || canceled ? QString()
                    : error.isEmpty() ? tr("The image could not be saved.") : error;
            });
    connect(m_exportThread, &QThread::finished, this, [this, finished]() {
        m_exportThread = nullptr;
        m_exportCancelFlag.reset();
        finished(m_exportWorkerCanceled, m_exportWorkerError);
    });
    m_exportThread->start();
}

void MainWindow::on_captureBtn_clicked()
{
    if (m_batchScreenshotRunning)
        return;
    if (!m_batchScreenshotSettings.enabled) {
        captureCurrentView(0);
        return;
    }
    if (m_exportInProgress) {
        showScreenshotToast(this, tr("Export in progress"),
                            tr("Wait for the current image export to finish."),
                            ToastPreset::INFORMATION);
        return;
    }
    runBatchScreenshots(m_batchScreenshotSettings.files,
                        m_batchScreenshotSettings.options, this);
}

void MainWindow::on_exportHiResBtn_pressed()
{
    if (m_batchScreenshotRunning)
        return;
    if (m_exportInProgress) {
        m_exportCancellationRequested = true;
        if (m_exportCancelFlag)
            m_exportCancelFlag->store(true);
        m_exportStatus->setText(tr("Cancelling export..."));
        return;
    }

    SeisFile *file = seisSrc.Sfile();
    if (!file || !file->Active()) {
        captureCurrentView(m_exportDpi);
        return;
    }

    m_exportInProgress = true;
    m_exportCancellationRequested = false;
    ui->exportHiResBtn->setToolTip(tr("Cancel high-resolution image export"));
    m_exportStatus->setText(tr("Rendering %1 DPI image...").arg(m_exportDpi));
    progressBar->setRange(0, 0);
    progressBar->show();
    statusBar()->repaint();

    const int requestedDpi = m_exportDpi;
    QTimer::singleShot(0, this, [this, requestedDpi]() {
        if (m_exportCancellationRequested) {
            finishHighResolutionExport();
            if (!m_closeAfterExport) {
                showScreenshotToast(this, tr("Export cancelled"),
                                    tr("The image was not saved."),
                                    ToastPreset::INFORMATION);
            }
            return;
        }
        statusBar()->repaint();
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        captureCurrentView(requestedDpi);
    });
}

void MainWindow::finishHighResolutionExport()
{
    m_exportInProgress = false;
    m_exportCancellationRequested = false;
    m_exportStatus->clear();
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    ui->exportHiResBtn->setToolTip(tr("Export high-resolution image"));
    if (m_closeAfterExport) {
        QTimer::singleShot(0, this, [this]() {
            m_closeAfterExport = false;
            close();
        });
    }
}

QString MainWindow::prepareScreenshot(int requestedDpi, QImage &image,
                                      SeisSectionCaptureSnapshot &snapshot)
{
    const bool exportHighResolution = requestedDpi > 0;
    const qreal captureScaleX =
        exportHighResolution
            ? static_cast<qreal>(requestedDpi) / timeView.dpiX()
            : timeView.devicePixelRatio();
    const qreal captureScaleY =
        exportHighResolution
            ? static_cast<qreal>(requestedDpi) / timeView.dpiY()
            : timeView.devicePixelRatio();
    const int captureDpiX =
        exportHighResolution
            ? requestedDpi
            : qMax(1, qRound(timeView.dpiX() * captureScaleX));
    const int captureDpiY =
        exportHighResolution
            ? requestedDpi
            : qMax(1, qRound(timeView.dpiY() * captureScaleY));
    const QRect captureRect(
        QPoint(0, 0),
        QSize(timeRightScrl->geometry().right() + 1,
              hdrsBottomScrl->geometry().bottom() + 1));
    const QSize captureSize(
        qMax(1, qRound(captureRect.width() * captureScaleX)),
        qMax(1, qRound(captureRect.height() * captureScaleY)));
    image = QImage(captureSize, QImage::Format_RGB32);
    if (image.isNull())
        return tr("Could not capture the visible seismic area.");

    image.fill(ui->seisFrame->palette().color(QPalette::Window));
    image.setDotsPerMeterX(
        qRound(captureDpiX * GfxStyle::MillimetersPerMeter /
               GfxStyle::MillimetersPerInch));
    image.setDotsPerMeterY(
        qRound(captureDpiY * GfxStyle::MillimetersPerMeter /
               GfxStyle::MillimetersPerInch));

    if (exportHighResolution) {
        const QPoint scrollOffset(
            seisScrl->horizontalScrollBar()->value(),
            seisScrl->verticalScrollBar()->value());
        const QRect visibleSeismicRect =
            QRect(scrollOffset, seisScrl->viewport()->size())
                .intersected(seisView.rect());
        const QPoint targetPosition =
            seisView.mapTo(ui->seisFrame, visibleSeismicRect.topLeft());
        if (!seisSct.createCaptureSnapshot(visibleSeismicRect, targetPosition,
                                           captureScaleX, captureScaleY,
                                           &snapshot)) {
            return tr("Could not prepare the seismic data for export.");
        }
    }

    QPainter capturePainter(&image);
    capturePainter.scale(captureScaleX, captureScaleY);
    QList<GfxView *> captureViews = {
        &timeView, &timeRightView, &hdrsView,
        &hdrsBottomView, &hlabView
    };
    if (exportHighResolution) {
        for (GfxView *view : captureViews)
            view->setCaptureScale(captureScaleY);
        timeLabel->setCaptureScale(captureScaleY);
        seisView.setCapturePaintSuppressed(true);
    }
    ui->seisFrame->render(&capturePainter, -captureRect.topLeft(),
                          QRegion(captureRect));
    capturePainter.end();
    if (exportHighResolution) {
        seisView.setCapturePaintSuppressed(false);
        timeLabel->setCaptureScale(0);
        for (GfxView *view : captureViews) {
            view->setCaptureScale(0);
            view->update();
        }
    }

    return {};
}

void MainWindow::captureCurrentView(int requestedDpi)
{
    const bool exportHighResolution = requestedDpi > 0;
    SeisFile *file = seisSrc.Sfile();
    if (!file || !file->Active()) {
        if (exportHighResolution)
            finishHighResolutionExport();
        showScreenshotToast(this, tr("Screenshot unavailable"),
                            tr("Open a seismic data file before capturing."),
                            ToastPreset::WARNING);
        return;
    }

    if (exportHighResolution)
        m_exportStatus->setText(tr("Preparing seismic data for rendering..."));
    QImage capturedImage;
    SeisSectionCaptureSnapshot seismicSnapshot;
    const QString preparationError =
        prepareScreenshot(requestedDpi, capturedImage, seismicSnapshot);
    if (!preparationError.isEmpty()) {
        if (exportHighResolution)
            finishHighResolutionExport();
        showScreenshotToast(this, tr("Screenshot failed"), preparationError,
                            ToastPreset::ERROR_NOTIFICATION);
        return;
    }

    const int horizontalOffset = seisScrl->horizontalScrollBar()->value();
    const int verticalOffset = seisScrl->verticalScrollBar()->value();
    const QSize visibleSize = seisScrl->viewport()->size();
    const double firstTrace =
        seisSrc.Tx(seisSct.pix2x(horizontalOffset));
    const double lastTrace =
        seisSrc.Tx(seisSct.pix2x(horizontalOffset + visibleSize.width()));
    const double firstTime = seisSct.pix2y(verticalOffset);
    const double lastTime =
        seisSct.pix2y(verticalOffset + visibleSize.height());

    const QFileInfo fileInfo(curFileName);
    QString captureFileName =
        QString("%1_%2_%3_%4_%5")
            .arg(fileInfo.baseName())
            .arg(qRound(qMin(firstTrace, lastTrace)) + 1)
            .arg(qRound(qMax(firstTrace, lastTrace)) + 1)
            .arg(QString::number(qMin(firstTime, lastTime), 'g', 8))
            .arg(QString::number(qMax(firstTime, lastTime), 'g', 8));

    if (ui->ckWiggle->isChecked()) {
        captureFileName += "_wiggle";
        if (ui->rbNon->isChecked())
            captureFileName += "_non";
        if (ui->rbNeg->isChecked())
            captureFileName += "_neg";
    }
    if (ui->ckGray->isChecked())
        captureFileName += "_gray";
    if (ui->ckColor->isChecked())
        captureFileName += "_color";
    if (ui->ckTimLines->isChecked())
        captureFileName += "_timeline";
    if (ui->ckFilt->isChecked()) {
        captureFileName +=
            QString("_filt_%1_%2_%3_%4")
                .arg(_f1)
                .arg(_f2)
                .arg(_f3)
                .arg(_f4);
    }
    if (ui->ckAgc->isChecked())
        captureFileName += "_agc";
    if (ui->ckNorm->isChecked())
        captureFileName += "_norm";
    if (ui->ckDly->isChecked())
        captureFileName += "_dly";
    if (exportHighResolution)
        captureFileName += QString("_%1").arg(requestedDpi);
    captureFileName += ".png";

    const QString outputPath =
        uniqueScreenshotPath(fileInfo.absolutePath(), captureFileName);

    if (exportHighResolution) {
        if (m_exportCancellationRequested) {
            finishHighResolutionExport();
            if (!m_closeAfterExport) {
                showScreenshotToast(this, tr("Export cancelled"),
                                    tr("The image was not saved."),
                                    ToastPreset::INFORMATION);
            }
            return;
        }

        startScreenshotExport(
            capturedImage, seismicSnapshot, outputPath, "png", true,
            [this, outputPath](bool canceled, const QString &error) {
                finishHighResolutionExport();
                if (m_closeAfterExport)
                    return;
                if (canceled) {
                    showScreenshotToast(this, tr("Export cancelled"),
                                        tr("The image was not saved."),
                                        ToastPreset::INFORMATION);
                } else if (!error.isEmpty()) {
                    showScreenshotToast(
                        this, tr("Screenshot failed"),
                        tr("Could not save the screenshot to %1: %2")
                            .arg(outputPath, error),
                        ToastPreset::ERROR_NOTIFICATION);
                } else {
                    showScreenshotToast(
                        this, tr("Image exported"),
                        tr("Image exported to %1")
                            .arg(QDir::toNativeSeparators(outputPath)),
                        ToastPreset::SUCCESS);
                }
            });
        return;
    }

    if (!capturedImage.save(outputPath, "PNG")) {
        showScreenshotToast(
            this, tr("Screenshot failed"),
            tr("Could not save the screenshot to %1").arg(outputPath),
            ToastPreset::ERROR_NOTIFICATION);
        return;
    }

    const QString successTitle =
        exportHighResolution ? tr("Image exported") : tr("Screenshot saved");
    const QString successText =
        exportHighResolution
            ? tr("Image exported to %1")
                  .arg(QDir::toNativeSeparators(outputPath))
            : tr("Screenshot saved to %1")
                  .arg(QDir::toNativeSeparators(outputPath));
    showScreenshotToast(this, successTitle, successText,
                         ToastPreset::SUCCESS);
}

void MainWindow::on_actionAxes_Setup_triggered()
{
    on_axisBtn_pressed();
}

void MainWindow::axesDlgEvent()
{
    QSettings settings("WW", "SeiSeeMp");
    settings.setValue("ColorMap", AxisDlg.colorMapIndex);
    settings.setValue("ColorMapName",
                      AxisDialog::colorMapNames().value(
                          AxisDlg.colorMapIndex));
    settings.setValue("ColorMapReversed", AxisDlg.colorMapReversed);

    if (colorMapMode)
        seisSct.setPal(AxisDialog::colorMapPalette(
            AxisDlg.colorMapIndex, AxisDlg.colorMapReversed));

    applyAxisFontSize(AxisDlg.fontSize);

    hdrsAxis.setHdrList(hdrAxisCk.List());
    hdrsBottomAxis.setHdrList(hdrAxisCk.List());
    hdrsLab.setHdrList(hdrAxisCk.List());

    double ti = AxisDlg.dT;
    bool tl = AxisDlg.tL;

    timeAxis.setTi(ti);
    timeRightAxis.setTi(ti);
    seisSct.setTi(ti);
    seisSct.setTl(tl);
    applyTimeAxisDisplaySettings();

    ui->ckTimLines->setChecked(tl);
    ArrangeSections();
}

void MainWindow::applyTimeAxisDisplaySettings()
{
    const bool seconds = AxisDlg.timeUnit == 1;
    timeAxis.setTimeUnitSeconds(seconds);
    timeRightAxis.setTimeUnitSeconds(seconds);

    applyTimeAxisLabel();
}

void MainWindow::applyTimeAxisLabel()
{
    if (!timeLabel)
        return;

    const QString unit = timeAxis.timeUnitSeconds()
                             ? QStringLiteral("s")
                             : QStringLiteral("ms");
    timeLabel->SetText(AxisDlg.showTimeUnit
                           ? QStringLiteral("Time (%1)").arg(unit)
                           : QStringLiteral("Time"));
}

void MainWindow::applyAxisFontSize(int size)
{
    if (timeLabel)
        timeLabel->SetFontSize(size);

    const QList<GfxView *> axisViews = {
        &timeView, &timeRightView, &hdrsView, &hdrsBottomView, &hlabView
    };
    for (GfxView *view : axisViews) {
        view->getGfx()->SetFontSize(size);
        view->update();
    }
}

void MainWindow::FillHdrListGrids()
{
    int n;
    int l;

    TrHdrDefList *List = TraceHdrsSet.List();

    l = List->count();

    hdrListCkGrid.setRowCount(l - 1);
    trcHdrGrid.setRowCount(l - 1);

    trcDatGrid.setRowCount(0);

    for (n = 1; n < l; n++) {
        TrHdrDef *h = List->item(n);

        hdrListCkGrid.setTag(n - 1, 0, h->edit);
        hdrListCkGrid.setCell(n - 1, 2, h->name);
        hdrListCkGrid.setCell(n - 1, 3, h->desc);
        hdrListCkGrid.setCell(n - 1, 1, h->bytesStr());
        hdrListCkGrid.setCheck(n - 1, 0, hdrListCk[h->name]);
        trcHdrGrid.setCell(n - 1, 1, h->bytesStr());
        trcHdrGrid.setCell(n - 1, 2, h->name);
        trcHdrGrid.setCell(n - 1, 3, h->desc);
        trcHdrGrid.setCell(n - 1, 0, "");
    }

    SetHdrDatList();
}

void MainWindow::FillHdrElstGrids()
{
    int n;
    int l;

    TrHdrDefList *List = TraceHdrsSet.List();

    l = List->count();

    hdrElstCkGrid.setRowCount(l - 1);
    trcHdrGrid.setRowCount(l - 1);

    trcDatGrid.setRowCount(0);

    for (n = 1; n < l; n++) {
        TrHdrDef *h = List->item(n);

        hdrElstCkGrid.setTag(n - 1, 0, h->edit);
        hdrElstCkGrid.setCell(n - 1, 2, h->name);
        hdrElstCkGrid.setCell(n - 1, 3, h->desc);
        hdrElstCkGrid.setCell(n - 1, 1, h->bytesStr());
        hdrElstCkGrid.setCheck(n - 1, 0, hdrElstCk[h->name]);
        trcHdrGrid.setCell(n - 1, 1, h->bytesStr());
        trcHdrGrid.setCell(n - 1, 2, h->name);
        trcHdrGrid.setCell(n - 1, 3, h->desc);
        trcHdrGrid.setCell(n - 1, 0, "");
    }

    SetHdrDatElst();
}

void MainWindow::hdreDlgEvent()
{
    FillHdrListGrids();
    FillHdrElstGrids();
}

void MainWindow::on_actionParameters_triggered()
{
    on_procParmBtn_pressed();
}

void MainWindow::on_actionHeader_Editor_triggered()
{
    on_btnEdHdr_clicked();
}

void MainWindow::on_btnEdHdr_clicked()
{
    EdHdrDlg.show();
}

void MainWindow::checkTxtHdrChange()
{
    bool changed = false;

    SeisFile *sf = seisSrc.Sfile();
    QString etxt = ui->TxtHdrEdit->toPlainText();

    if (sf && sf->Active()) {
        if (etxt != sf->TxtHed())
            changed = true;
    }

    ui->btnTxtRst->setEnabled(changed);
    ui->btnTxtUpd->setEnabled(changed);
}

void MainWindow::loadTxtHdr()
{
    FILE *inpf;

    int i, n;
    char s[128];

    QString S;

    ui->TxtHdrEdit->clear();

    inpf = fopen_q(txtHdrFile, "r");

    if (inpf == NULL) {
        QMessageBox::critical(this, "Error",
                              "Cannot open text file: " + txtHdrFile,
                              QMessageBox::Discard);
        return;
    }

    for (n = 0; n < 40; n++) {
        if (fgets(s, 80, inpf) == NULL)
            break;

        int l = strlen(s);

        for (i = 0; i < l; i++) {
            if (s[i] < 32)
                s[i] = ' ';
        }

        for (i = l - 1; i >= 0; i++) {
            if (s[i] == ' ')
                s[i] = 0;
            else
                break;
        }

        S = s;
        ui->TxtHdrEdit->insertPlainText(S + "\n");
    }

    //  Modified = CheckChanges();
    fclose(inpf);

    QTextCursor tmpCursor = ui->TxtHdrEdit->textCursor();
    tmpCursor.movePosition(QTextCursor::Start, QTextCursor::MoveAnchor, 1);
    ui->TxtHdrEdit->setTextCursor(tmpCursor);
    on_TxtHdrEdit_cursorPositionChanged();
}

void MainWindow::exportTxtHdr(QString fileName)
{
    SeisFile *sf = seisSrc.Sfile();
    if (!sf || !sf->Active())
        return;

    QFile file(fileName);
    bool ok = file.open(QIODevice::ReadWrite);

    if (!ok) {
        showScreenshotToast(
            this, tr("Text header export failed"),
            tr("Cannot create %1: %2")
                .arg(QDir::toNativeSeparators(fileName), file.errorString()),
            ToastPreset::ERROR_NOTIFICATION);
        return;
    }

    QTextStream stream(&file);
    stream << sf->TxtHed();
    stream.flush();
    const bool streamOk = stream.status() == QTextStream::Ok;
    const bool fileOk = file.flush();
    if (!streamOk || !fileOk) {
        QString reason = file.errorString();
        if (reason.isEmpty())
            reason = tr("The file could not be completely written.");
        showScreenshotToast(
            this, tr("Text header export failed"),
            tr("Cannot write %1: %2")
                .arg(QDir::toNativeSeparators(fileName), reason),
            ToastPreset::ERROR_NOTIFICATION);
        return;
    }
    file.close();

    //  Modified = CheckChanges();
}

void MainWindow::on_btnTxtRd_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(
        this, "Load Text Header from File", txtHdrDir,
        "Text File (*.txt);;All Files (*)");
    if (fileName == "") {
        return;
    }

    QFileInfo fi(fileName);
    txtHdrDir = fi.dir().absolutePath();
    txtHdrFile = fi.absoluteFilePath();

    loadTxtHdr();
}

void MainWindow::on_actionLoad_Text_Header_from_File_triggered()
{
    on_btnTxtRd_clicked();
}

void MainWindow::on_actionExport_Text_Header_to_File_triggered()
{
    QString fileName = QFileDialog::getSaveFileName(
        this, "Export Text Header from File", txtHdrDir, "Text File (*.txt)");
    if (fileName == "") {
        return;
    }

    QFileInfo fi(fileName);
    txtHdrDir = fi.dir().absolutePath();

    exportTxtHdr(fileName);
}

void MainWindow::on_btnTxtRdx_clicked()
{
    if (txtHdrFile != "") {
        loadTxtHdr();
    }
}

void MainWindow::on_btnTxtRst_clicked()
{
    SeisFile *sf = seisSrc.Sfile();
    ui->TxtHdrEdit->clear();
    ui->TxtHdrEdit->insertPlainText(sf->TxtHed());
    ui->TxtHdrEdit->document()->clearUndoRedoStacks();
    checkTxtHdrChange();
}

void MainWindow::on_btnTxtUpd_clicked()
{
    SeisFile *sf = seisSrc.Sfile();

    if (!sf->UpdateTxtHed(ui->TxtHdrEdit->toPlainText())) {
        QMessageBox::critical(this, "Error", "Cannot Update Text Hdr",
                              QMessageBox::Discard);
    }
    checkTxtHdrChange();
}

void MainWindow::on_ckTrEd_toggled(bool checked)
{
    Q_UNUSED(checked);
    FillBinHdrGrid();
}

void MainWindow::binHdrGridChangedEvent()
{
    if (busy)
        return;

    checkBinHdrChange();
}

void MainWindow::on_btnBinRst_clicked()
{
    FillBinHdrGrid();
    checkBinHdrChange();
}

void MainWindow::on_btnBinUpd_clicked()
{
    int n;
    QVector<QString> vals;
    int nr = binHdrGrid.RowCount();
    SeisFile *sf = seisSrc.Sfile();

    for (n = 0; n < nr; n++) {
        QString s = binHdrGrid.Cell(n, 0);
        vals.append(s);
    }

    sf->UpdateBinHed(vals);
    checkBinHdrChange();
}

void MainWindow::on_InfoTab_currentChanged(int index)
{
    Q_UNUSED(index);
    // ui->InfoTab;
}

void MainWindow::on_btnLastTr_clicked()
{
    hdrListDtGrid.setCurCell(hdrListDtGrid.rowCount() - 1);
}

void MainWindow::on_btnFirstTr_clicked()
{
    hdrListDtGrid.setCurCell(0);
}

void MainWindow::SaveSval()
{
    QString sval = ui->cbSval->currentText();

    if (ui->cbSval->findText(sval) < 0) {
        ui->cbSval->addItem(sval);
    }
}

void MainWindow::FindTrace(QString dir)
{
    QString sidx = ui->cbSidx->currentText();
    QString sval = ui->cbSval->currentText();
    QString sign = ui->cbSsign->currentText();

    bool ok;
    double val = sval.toDouble(&ok);
    if (!ok)
        return;

    SaveSval();

    if (sidx == "Trace" && val > 0) {
        hdrListDtGrid.setCurCell(val - 1);
    } else {
        SeisFile *sf = seisSrc.Sfile();
        int cidx = hdrListDtGrid.curRow();

        emit stop_find();

        SetSearchControls(false);

        QThread *thread = new QThread;

        TraceFindWorker *worker =
            new TraceFindWorker(sf, cidx, sidx, val, dir, sign);

        worker->moveToThread(thread);
        connect(thread, SIGNAL(started()), worker, SLOT(process()));
        connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
        connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
        connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
        connect(worker, SIGNAL(efind(int)), this, SLOT(x_find(int)));
        connect(worker, SIGNAL(eprogr(int, QString)), this,
                SLOT(x_progr(int, QString)));
        connect(worker, SIGNAL(efin(QString)), this, SLOT(x_find_fin(QString)));

        connect(this, SIGNAL(stop_find()), worker, SLOT(stop()),
                Qt::DirectConnection);

        thread->start();
    }
}

/*
void MainWindow::x_pers (int pers)
{
//    ShowProgress("",pers);
//    progressBar->setValue(pers);
//    int x = pers;
//    m_statMess->setText(QString::number(pers));
}
*/
void MainWindow::x_find(int tridx)
{
    hdrListDtGrid.setCurCell(tridx);
    ShowProgress("", -1);
}

void MainWindow::x_find_fin(QString mess)
{
    SetSearchControls(true);
    ShowProgress(mess, -1);
}

void MainWindow::SetTrEdCurVal()
{
    qint64 n = hdrListDtGrid.curRow();
    qint64 c = hdrListDtGrid.curCol();
    QString lab = ui->lbElab->text();

    SeisFile *sf = seisSrc.Sfile();

    if (lab == "Trace") {
        ui->cbEnval->setEnabled(false);
        ui->btnUpdTrh->setEnabled(false);
    } else {
        ui->cbEnval->setEnabled(true);
        //    ui->btnUpdTrh->setEnabled(true);
    }

    if (n < 0 || !sf || !sf->Active() || n >= sf->Nt()) {
        ui->edEcval->setText("");
    } else {
        bool ok;
        double vn = ui->cbEnval->currentText().toDouble(&ok);

        double vc = sf->Rh(n, lab);
        ui->edEcval->setText(QString::number(vc));

        if (ok && vc != vn) {
            ui->btnUpdTrh->setEnabled(true);
        } else {
            ui->btnUpdTrh->setEnabled(false);
        }
    }
}

void MainWindow::SetSearchControls(bool on)
{
    QString lab = ui->cbSidx->currentText();

    ui->lbElab->setText(lab);
    SetTrEdCurVal();

    if (on) {
        if (lab == "Trace") {
            ui->btnSfwd->setEnabled(false);
            ui->btnSbkw->setEnabled(false);
            ui->btnSbin->setEnabled(true);
        } else {
            ui->btnSfwd->setEnabled(true);
            ui->btnSbkw->setEnabled(true);
            ui->btnSbin->setEnabled(true);
        }
        ui->btnSstop->setEnabled(false);
    } else {
        ui->btnSfwd->setEnabled(false);
        ui->btnSbkw->setEnabled(false);
        ui->btnSbin->setEnabled(false);
        ui->btnSstop->setEnabled(true);
    }
}

void MainWindow::on_cbSval_editTextChanged(const QString &arg1)
{
    Q_UNUSED(arg1);
    QString txt = ui->cbSval->currentText();
}

void MainWindow::on_cbSidx_currentIndexChanged(const QString &arg1)
{
    Q_UNUSED(arg1);
    SetSearchControls(true);
}

void MainWindow::on_btnSbin_clicked()
{
    FindTrace("=");
}

void MainWindow::on_btnSfwd_clicked()
{
    FindTrace(">");
}

void MainWindow::on_btnSbkw_clicked()
{
    FindTrace("<");
}

void MainWindow::on_btnSstop_clicked()
{
    emit stop_find();
}

void MainWindow::on_btnUpdTrh_clicked()
{
    bool ok;
    double vn = ui->cbEnval->currentText().toDouble(&ok);
    if (!ok)
        return;

    long long n = hdrListDtGrid.curRow();
    QString lab = ui->lbElab->text();

    SeisFile *sf = seisSrc.Sfile();

    if (n < 0 || !sf || !sf->Active() || n >= sf->Nt())
        return;

    if (sf->Wh(n, lab, vn)) {
        SetTrEdCurVal();
        sf->Reset();
        SetHdrDatList();
        SelectTrace(n);

        QString enval = ui->cbEnval->currentText();

        if (ui->cbEnval->findText(enval) < 0) {
            ui->cbEnval->addItem(enval);
        }
    }
}

void MainWindow::on_cbEnval_editTextChanged(const QString &arg1)
{
    Q_UNUSED(arg1);
    SetTrEdCurVal();
}

void MainWindow::on_btnCkAll_clicked()
{
    hdrListCkGrid.setColCheck(0, 2);
    SetHdrDatList();
}

void MainWindow::on_btnCkNon_clicked()
{
    hdrListCkGrid.setColCheck(0, 0);
    SetHdrDatList();
}

void MainWindow::on_btnCkNonE_clicked()
{
    hdrElstCkGrid.setColCheck(0, 0);
    SetHdrDatElst();
}

void MainWindow::on_edExpr_textChanged(const QString &arg1)
{
    if (busy)
        return;

    if (eExpIdx < 2)
        return;

    hdrElstDtGrid.setColLabel(eExpIdx, arg1);
    QString name = hdrElstDtGrid.colLabel(eExpIdx - 1);

    SeisTrExpr expr(arg1);

    QPalette *palette = new QPalette();

    if (expr.Error())
        palette->setColor(QPalette::Text, Qt::red);
    else
        palette->setColor(QPalette::Text, Qt::black);

    ui->edExpr->setPalette(*palette);

    exprList[name] = expr;

    hdrElstDtGrid.update();
}

void MainWindow::hdrListDtGridHeaderEvent(int col)
{
    Q_UNUSED(col);
    /*
        QString lab = hdrListDtGrid.ColLabel(col);
        int i = ui->cbSidx->findText(lab);
        ui->cbSidx->setCurrentIndex(i);
    */
}

void MainWindow::hdrElstDtGridHeaderEvent(int col)
{
    if (col < 1)
        return;

    busy = true;

    hdrElstDtGrid.setColHdrBgc(-1); // reset all

    int n = (col - 1) / 2;
    n = n * 2 + 1;

    //  hdrElstDtGrid.setColLabBg(n,   Qt::cyan);
    //  hdrElstDtGrid.setColLabBg(n+1, Qt::cyan);

    hdrElstDtGrid.setColHdrBgc(n, Qt::cyan);
    hdrElstDtGrid.setColHdrBgc(n + 1, Qt::cyan);

    ui->edExpr->setEnabled(true);
    ui->edExpr->setText(hdrElstDtGrid.colLabel(n + 1));
    eExpIdx = n + 1;

    busy = false;
    //  qDebug()<< "n=" << n;
}

void MainWindow::on_btnNexp_clicked()
{
    if (ui->edExpr->isEnabled()) {
        ui->edExpr->setText(ui->edExpr->text() + "N");
    }
}

void MainWindow::on_btnLexp_clicked()
{
    if (ui->edExpr->isEnabled()) {
        ui->edExpr->setText(ui->edExpr->text() + "L");
    }
}

void MainWindow::on_btnHexp_clicked()
{
    if (!ui->edExpr->isEnabled())
        return;

    SeisFile *sf = seisSrc.Sfile();
    if (!sf)
        return;

    int r = hdrElstCkGrid.curRow();

    TrHdrDef *h = sf->THdef(r + 1);

    QString s;

    s.sprintf("H(%d,%d)", h->pos, h->frmt);

    ui->edExpr->setText(ui->edExpr->text() + s);
}

void MainWindow::on_btnClrExp_clicked()
{
    if (ui->edExpr->isEnabled()) {
        ui->edExpr->setText("");
    }
}

void MainWindow::setEnabledAllBtns(QWidget *box, bool enabled)
{
    QList<QWidget *> widgets = box->findChildren<QWidget *>();

    foreach (QWidget *widget, widgets) {
        QString c = widget->metaObject()->className();

        if (c == "QPushButton" || c == "QToolButton") {
            widget->setEnabled(enabled);
        }
    }
}

void MainWindow::ClrUndoE()
{
    unlink_q(undofn);
    ui->btnUndE->setEnabled(false);
}

void MainWindow::on_btnUpdE_clicked()
{
    if (expu_running) {
        emit stop_expu();
        return;
    }

    SeisFile *sf = seisSrc.Sfile();

    if (!sf || !sf->Active())
        return;

    ui->btnUpdE->setIcon(QIcon(":/images/stop.png"));

    expu_running = true;

    QThread *thread = new QThread;

    ChangeThExprWorker *worker =
        new ChangeThExprWorker(sf, exprList, undofn, 0);

    worker->moveToThread(thread);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
    connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
    connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
    connect(worker, SIGNAL(eprogr(int, QString)), this,
            SLOT(x_progr(int, QString)));
    connect(worker, SIGNAL(efin(QString)), this, SLOT(x_fin_e(QString)));

    connect(this, SIGNAL(stop_expu()), worker, SLOT(stop()),
            Qt::DirectConnection);

    thread->start();

    ui->HdrBox->setEnabled(false);
    ui->dirGroup->setEnabled(false);
    ui->SeisTab->setTabEnabled(0, false);
    ui->hdrsLstTab->setTabEnabled(0, false);
    ui->HeBox->setEnabled(false);
    ui->edExpr->setEnabled(false);
    hdrElstDtGrid.setEnabled(false);
    setEnabledAllBtns(ui->EcBox, false);
    ui->btnUpdE->setEnabled(true);
}

void MainWindow::x_fin_e(QString mess)
{
    expu_running = false;
    ui->btnUpdE->setIcon(QIcon(":/images/FileSave.png"));
    ShowProgress(mess, -1);

    ui->HdrBox->setEnabled(true);
    ui->dirGroup->setEnabled(true);
    ui->SeisTab->setTabEnabled(0, true);
    ui->hdrsLstTab->setTabEnabled(0, true);
    ui->HeBox->setEnabled(true);
    ui->edExpr->setEnabled(true);
    hdrElstDtGrid.setEnabled(true);
    setEnabledAllBtns(ui->EcBox, true);

    if (mess == "Undone" || mess == "Undo error") {
        ClrUndoE();
    } else {
        ui->btnUndE->setEnabled(true);
        undoList = exprList;
    }
}

void MainWindow::on_btnUndE_clicked()
{
    SeisFile *sf = seisSrc.Sfile();

    if (!sf || !sf->Active())
        return;

    QThread *thread = new QThread;

    ChangeThExprWorker *worker =
        new ChangeThExprWorker(sf, undoList, undofn, 1);

    worker->moveToThread(thread);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, SIGNAL(finished()), thread, SLOT(quit()));
    connect(worker, SIGNAL(finished()), worker, SLOT(deleteLater()));
    connect(thread, SIGNAL(finished()), thread, SLOT(deleteLater()));
    connect(worker, SIGNAL(eprogr(int, QString)), this,
            SLOT(x_progr(int, QString)));
    connect(worker, SIGNAL(efin(QString)), this, SLOT(x_fin_e(QString)));

    connect(this, SIGNAL(stop_expu()), worker, SLOT(stop()),
            Qt::DirectConnection);

    thread->start();

    ui->HdrBox->setEnabled(false);
    ui->dirGroup->setEnabled(false);
    ui->SeisTab->setTabEnabled(0, false);
    ui->hdrsLstTab->setTabEnabled(0, false);
    ui->HeBox->setEnabled(false);
    ui->edExpr->setEnabled(false);
    hdrElstDtGrid.setEnabled(false);
    setEnabledAllBtns(ui->EcBox, false);
}

void MainWindow::on_actionSave_As_triggered()
{
    SeisFile *sf = seisSrc.Sfile();

    if (!sf || !sf->Active())
        return;

    SaveAsDlg.sf = sf;
    SaveAsDlg.savDir = &savDir;
    SaveAsDlg.curDir = QDir(curDir).absolutePath();
    SaveAsDlg.show();
}

void MainWindow::on_actionDifference_triggered()
{
    SeisFile *sf = seisSrc.Sfile();

    if (!sf || !sf->Active())
        return;

    DiffDlg.sf = sf;
    DiffDlg.savDir = &savDir;
    DiffDlg.curDir = QDir(curDir).absolutePath();
    DiffDlg.show();
}

void MainWindow::on_btnLastTr_2_clicked()
{
    hdrElstDtGrid.setCurCell(hdrListDtGrid.rowCount() - 1);
}

void MainWindow::on_btnFirstTr_2_clicked()
{
    hdrElstDtGrid.setCurCell(0);
}

void MainWindow::on_autoGainBtn_clicked()
{
    seisSct.selTr();

    if (ui->ckNorm->isChecked() || ui->ckAgc->isChecked()) {
        seisSct.setGc(2);
        seisSct.setGw(2);
    } else {
        if (seisSct.selTr() >= 0) {
            float a = seisSct.getSelMaxAmp();
            if (a != 0) {
                double g = 2 / a;
                seisSct.setGc(g);
                seisSct.setGw(g);
            }
        }
    }

    FillEdits();
}

void MainWindow::on_rbDirNorm_toggled(bool checked)
{
    if (checked) {
        SeisFile *sf = seisSrc.Sfile();

        if (sf == NULL)
            return;

        seisSct.setX1(-1);
        seisSct.setX2(sf->Nt());
        hdrsAxis.setX1(-1);
        hdrsAxis.setX2(sf->Nt());
        hdrsBottomAxis.setX1(-1);
        hdrsBottomAxis.setX2(sf->Nt());
    }
}

void MainWindow::on_rbDirRev_toggled(bool checked)
{
    if (checked) {
        SeisFile *sf = seisSrc.Sfile();

        if (sf == NULL)
            return;

        seisSct.setX1(sf->Nt());
        seisSct.setX2(-1);
        hdrsAxis.setX1(sf->Nt());
        hdrsAxis.setX2(-1);
        hdrsBottomAxis.setX1(sf->Nt());
        hdrsBottomAxis.setX2(-1);
    }
}

void MainWindow::on_ckTimLines_toggled(bool checked)
{
    seisSct.setTl(checked);
}

bool MainWindow::openFile(const QString &fileName)
{
    if (fileName.isEmpty())
        return false;

    QFileInfo fi(fileName);
    if (!fi.exists() || !fi.isFile())
        return false;

    const QString absPath = fi.absoluteFilePath();
    QByteArray qfn = absPath.toLocal8Bit();
    const char *fname = qfn.data();

    int frm = 0;
    int cgg = 0, junk = 0, swap = 0;

    if (is_cst_f(fname)) {
        frm = 3;
    } else if (is_su_f(fname, swap)) {
        frm = 2;
    } else if (is_segy_f(fname, swap, cgg, junk) == 1) {
        frm = 1;
    } else {
        const QString ext = fi.suffix().toLower();
        if (ext == "sgy" || ext == "segy") {
            frm = 1;
        } else if (ext == "su") {
            frm = 2;
        } else if (ext == "cst") {
            frm = 3;
        } else {
            return false;
        }
    }

    setWindowTitle("");
    curFileName = absPath;

    OpenSeisFile(frm);

    ChangeDataDir(fi.dir().absolutePath(), fi.fileName());
    return true;
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        const QList<QUrl> urls = event->mimeData()->urls();
        for (const QUrl &url : urls) {
            if (url.isLocalFile()) {
                const QString ext = QFileInfo(url.toLocalFile()).suffix().toLower();
                if (ext == "sgy" || ext == "segy" || ext == "su" || ext == "cst") {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
    }
    QMainWindow::dragEnterEvent(event);
}

void MainWindow::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        const QList<QUrl> urls = event->mimeData()->urls();
        for (const QUrl &url : urls) {
            if (url.isLocalFile()) {
                const QString ext = QFileInfo(url.toLocalFile()).suffix().toLower();
                if (ext == "sgy" || ext == "segy" || ext == "su" || ext == "cst") {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
    }
    QMainWindow::dragMoveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            if (openFile(url.toLocalFile())) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    QMainWindow::dropEvent(event);
}

bool MainWindow::eventFilter(QObject *object, QEvent *event)
{
    if (velocityDialog && velocityDialog->isArmed()) {
        QWidget *widget = qobject_cast<QWidget *>(object);
        if (event->type() == QEvent::KeyPress && widget &&
            (widget->window() == this || widget->window() == velocityDialog)) {
            auto key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                if (velocityDialog->hasFirstPoint())
                    velocityDialog->cancel();
                else
                    velocityDialog->setArmed(false);
                return true;
            }
            auto edit = qobject_cast<QLineEdit *>(widget);
            if (key->matches(QKeySequence::Undo) &&
                (!edit || edit->isReadOnly())) {
                velocityDialog->undo();
                return true;
            }
        }
        if (object == &seisView || object == seisScrl->viewport() ||
            object == seisScrl) {
            if (event->type() == QEvent::Wheel)
                return true;
            if (event->type() == QEvent::MouseButtonRelease ||
                event->type() == QEvent::MouseButtonDblClick)
                return true;
            if (event->type() == QEvent::MouseButtonPress ||
                event->type() == QEvent::MouseMove) {
                auto mouse = static_cast<QMouseEvent *>(event);
                const QPoint p = seisView.mapFrom(widget, mouse->pos());
                if (event->type() == QEvent::MouseButtonPress &&
                    mouse->button() == Qt::RightButton) {
                    if (velocityDialog->hasFirstPoint())
                        velocityDialog->cancel();
                    else
                        velocityDialog->setArmed(false);
                    return true;
                }
                if (seisView.rect().contains(p)) {
                    const int trace = qRound(seisSrc.Tx(seisSct.pix2x(p.x())));
                    const double time = seisSct.pix2y(p.y()) * 1000;
                    const bool commit =
                        event->type() == QEvent::MouseButtonPress &&
                        mouse->button() == Qt::LeftButton;
                    if (event->type() == QEvent::MouseMove || commit)
                        velocityDialog->point(trace, time,
                                              ui->ckDly->isChecked(), commit);
                }
                return true;
            }
        }
    }
    if (event->type() == QEvent::KeyPress &&
        (object == &comparisonGrid || object == comparisonGrid.viewport()) &&
        (comparisonGrid.hasFocus() || comparisonGrid.viewport()->hasFocus())) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->modifiers() == Qt::NoModifier) {
            const int count = comparisonFiles.size();
            const int currentRow = comparisonGrid.curRow();
            int targetRow = -1;
            switch (keyEvent->key()) {
            case Qt::Key_Up:
            case Qt::Key_Left:
                targetRow = currentRow < 0
                                ? count - 1
                                : (currentRow + count - 1) % count;
                break;
            case Qt::Key_Down:
            case Qt::Key_Right:
                targetRow = currentRow < 0 ? 0 : (currentRow + 1) % count;
                break;
            default:
                if (keyEvent->key() >= Qt::Key_1 &&
                    keyEvent->key() <= Qt::Key_9) {
                    targetRow = keyEvent->key() - Qt::Key_1;
                } else if (keyEvent->key() == Qt::Key_0) {
                    targetRow = 9;
                } else {
                    break;
                }
                if (targetRow >= count)
                    targetRow = -1;
                if (targetRow >= 0)
                    comparisonGrid.setCurCell(targetRow);
                return true;
            }

            if (count > 0 && targetRow >= 0)
                comparisonGrid.setCurCell(targetRow);
            return true;
        }
    }

    if (event->type() == QEvent::DragEnter) {
        QDragEnterEvent *dee = static_cast<QDragEnterEvent *>(event);
        if (dee->mimeData()->hasUrls()) {
            const QList<QUrl> urls = dee->mimeData()->urls();
            for (const QUrl &url : urls) {
                if (url.isLocalFile()) {
                    const QString ext = QFileInfo(url.toLocalFile()).suffix().toLower();
                    if (ext == "sgy" || ext == "segy" || ext == "su" || ext == "cst") {
                        dee->acceptProposedAction();
                        return true;
                    }
                }
            }
        }
    } else if (event->type() == QEvent::DragMove) {
        QDragMoveEvent *dme = static_cast<QDragMoveEvent *>(event);
        if (dme->mimeData()->hasUrls()) {
            const QList<QUrl> urls = dme->mimeData()->urls();
            for (const QUrl &url : urls) {
                if (url.isLocalFile()) {
                    const QString ext = QFileInfo(url.toLocalFile()).suffix().toLower();
                    if (ext == "sgy" || ext == "segy" || ext == "su" || ext == "cst") {
                        dme->acceptProposedAction();
                        return true;
                    }
                }
            }
        }
    } else if (event->type() == QEvent::Drop) {
        QDropEvent *de = static_cast<QDropEvent *>(event);
        if (de->mimeData()->hasUrls()) {
            const QList<QUrl> urls = de->mimeData()->urls();
            for (const QUrl &url : urls) {
                if (url.isLocalFile()) {
                    if (openFile(url.toLocalFile())) {
                        de->acceptProposedAction();
                        return true;
                    }
                }
            }
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::on_actionOpen_File_triggered()
{
    QString fileName =
        QFileDialog::getOpenFileName(this, "Load Text Header from File", curDir,
                                     "Any file (*);;"
                                     "SEG-Y file (*.sgy);;"
                                     "SEG-Y file (*.segy);;"
                                     "CST file (*cst)");
    if (fileName.isEmpty()) {
        return;
    }

    if (!openFile(fileName)) {
        QMessageBox::critical(
            this, "Error", "Unknown format for seismic file: " + fileName,
            QMessageBox::Discard);
    }
}

void MainWindow::on_ckDly_toggled(bool checked)
{
    Q_UNUSED(checked);

    SeisFile *sf = seisSrc.Sfile();
    if (!sf)
        return;

    _dly_min = 0;
    _dly_max = 0;

    if (ui->ckDly->isChecked() && sf->ThIdx("DELRECT") >= 0) {
        ScanDelay();
        return;
    }

    InitSeisView();
}

void MainWindow::on_actionMetrics_triggered()
{
    SeisFile *sf = seisSrc.Sfile();
    if (!sf || !sf->Active()) return;
    MetricsDlg.sf = sf;
    MetricsDlg.curDir = QDir(curDir).absolutePath();
    MetricsDlg.savDir = &savDir;
    MetricsDlg.show();
}

void MainWindow::setupSpectrumTools()
{
    seisView.setMouseTracking(true);
    connect(ui->actionVelocityPicking, &QAction::triggered, this,
            &MainWindow::showVelocityPicking);
    connect(ui->velocityBtn, &QPushButton::clicked, this,
            &MainWindow::showVelocityPicking);
    connect(&seisView, &GfxView::overlayPaint, this,
            [this](QPainter *painter) { paintVelocityOverlay(*painter); });
    seisScrl->setObjectName("seismicScrollArea");
    connect(ui->actionFrequencySpectrum, &QAction::triggered, this, &MainWindow::showFrequencySpectrum);
    connect(ui->actionFkSpectrum, &QAction::triggered, this, &MainWindow::showFkSpectrum);
    connect(ui->frequencyBtn, &QPushButton::clicked, this, &MainWindow::showFrequencySpectrum);
    connect(ui->fkBtn, &QPushButton::clicked, this,
            &MainWindow::showFkSpectrum);
    connect(seisScrl, &MyScrollArea::selectionChanged, this,
            [this](const QRect &rectangle) {
                if (selectionOwner)
                    captureSpectrumRange(selectionOwner, rectangle);
            });
}

void MainWindow::showFkSpectrum()
{
    showSpectrum(false);
}
void MainWindow::showFrequencySpectrum()
{
    showSpectrum(true);
}

void MainWindow::showSpectrum(bool frequencyOnly)
{
    SeisFile *file = seisSrc.Sfile();
    if (!file || !file->Active() || !ui->seisFrame->isVisible())
        return;
    SpectrumDialog *&dialog = frequencyOnly ? frequencyDialog : fkDialog;
    if (!dialog) {
        dialog = frequencyOnly ? static_cast<SpectrumDialog *>(new FrequencySpectrumDialog(file, curDir, this))
                               : static_cast<SpectrumDialog *>(new FkSpectrumDialog(file, curDir, this));
        SpectrumDialog *target = dialog;
        connect(target, &SpectrumDialog::inputRangeChanged, this,
                [this, target]() {
                    if (selectionOwner == target) {
                        spectrumSelectionHasRange = true;
                        syncSpectrumSelectionRectangle();
                    }
                });
        if (frequencyOnly)
            connect(this, &MainWindow::traceSelectionChanged,
                    static_cast<FrequencySpectrumDialog *>(target), &FrequencySpectrumDialog::setMainTrace);
        connect(target, &SpectrumDialog::currentViewRequested, this,
                [this, target]() {
                    captureSpectrumRange(target, seisScrl->viewport()->rect());
                });
        connect(target, &SpectrumDialog::selectionRequested, this,
                [this, target](bool enabled) {
                    setSpectrumSelection(target, enabled);
                });
        captureSpectrumRange(target, seisScrl->viewport()->rect());
    }
    dialog->setSource(file);
    dialog->setExportDpi(m_exportDpi);
    if (frequencyOnly)
        static_cast<FrequencySpectrumDialog *>(dialog)->setMainTrace(seisSct.selTr() + 1);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::captureSpectrumRange(SpectrumDialog *dialog,
                                      const QRect &rectangle)
{
    SeisFile *file = seisSrc.Sfile();
    if (!file || !file->Active() || file->Nt() < 1 || file->Ns() < 1 ||
        file->Si() <= 0)
        return;
    // Scroll viewport pixels -> plot pixels -> physical coordinates -> file
    // indices.
    const QRect area =
        rectangle.intersected(QRect(seisView.pos(), seisView.size()));
    if (area.isEmpty())
        return;
    const QPoint a = area.topLeft() - seisView.pos();
    const QPoint b = area.bottomRight() - seisView.pos();
    const double x0 = seisSrc.Tx(seisSct.pix2x(a.x()));
    const double x1 = seisSrc.Tx(seisSct.pix2x(b.x()));
    const int firstTrace =
        qBound(0, int(std::ceil(qMin(x0, x1) - 1e-7)), file->Nt() - 1);
    const int lastTrace = qBound(
        firstTrace, int(std::floor(qMax(x0, x1) + 1e-7)), file->Nt() - 1);
    const double y0 = seisSct.pix2y(a.y()), y1 = seisSct.pix2y(b.y());
    const int firstSample = qBound(
        0, int(std::ceil(qMin(y0, y1) / file->Si() - 1e-7)), file->Ns() - 1);
    const int lastSample =
        qBound(firstSample, int(std::floor(qMax(y0, y1) / file->Si() + 1e-7)),
               file->Ns() - 1);
    dialog->setInitialRange(firstTrace + 1, lastTrace + 1,
                            firstSample * file->Si() * 1000,
                            lastSample * file->Si() * 1000);
}

void MainWindow::setSpectrumSelection(SpectrumDialog *dialog, bool enabled)
{
    if (enabled && velocityDialog)
        velocityDialog->setArmed(false);
    if (!enabled && selectionOwner != dialog)
        return;
    if (enabled && selectionOwner && selectionOwner != dialog) {
        auto button = selectionOwner->findChild<QPushButton *>("fkSelect");
        if (button)
            button->setChecked(false);
    }
    selectionOwner = enabled ? dialog : nullptr;
    spectrumSelectionHasRange = false;
    seisScrl->setSelectionMode(enabled);
    setAnalysisNavigationLocked(enabled);
}

void MainWindow::syncSpectrumSelectionRectangle()
{
    if (!selectionOwner || !spectrumSelectionHasRange)
        return;
    SeisFile *file = seisSrc.Sfile();
    if (!file || !file->Active() || file->Nt() < 1 || file->Ns() < 1 ||
        file->Si() <= 0)
        return;
    const QRectF range = selectionOwner->inputRange();
    // Preserve the requested trace/time range across files. Only its visible
    // projection is clipped; a shorter file must not overwrite the inputs.
    const double first = qMax(1.0, range.left());
    const double last = qMin(double(file->Nt()), range.right());
    const double start = qMax(0.0, range.top());
    const double end =
        qMin((file->Ns() - 1) * file->Si() * 1000, range.bottom());
    if (first > last || start > end) {
        seisScrl->clearSelectionRectangle();
        return;
    }
    const QPoint a(seisSct.x2pix(seisSrc.Tp(first - 1)),
                   seisSct.y2pix(start / 1000));
    const QPoint b(seisSct.x2pix(seisSrc.Tp(last - 1)),
                   seisSct.y2pix(end / 1000));
    seisScrl->setSelectionRectangle(
        QRect(a, b).normalized().translated(seisView.pos()));
}

void MainWindow::setAnalysisNavigationLocked(bool enabled)
{
    // Both axis scrollbars and the normal controls must honor selection mode.
    const QList<QWidget *> navigation = {ui->zoomAllBtn,
                                         ui->zoomVallBtn,
                                         ui->zoomHallBtn,
                                         ui->zoomInBtn,
                                         ui->zoomOutBtn,
                                         ui->zoomWinBtn,
                                         ui->zoomPreBtn,
                                         ui->edTr,
                                         ui->edTm,
                                         ui->TrSlider,
                                         ui->TmSlider,
                                         ui->rbDirRev,
                                         ui->rbDirNorm,
                                         horizontalAxisScrollBar,
                                         verticalAxisScrollBar,
                                         ui->ckDly,
                                         seisScrl->horizontalScrollBar(),
                                         seisScrl->verticalScrollBar(),
                                         hdrsScrl->horizontalScrollBar(),
                                         hdrsBottomScrl->horizontalScrollBar(),
                                         timeScrl->verticalScrollBar(),
                                         timeRightScrl->verticalScrollBar()};
    for (auto widget : navigation) {
        if (enabled) {
            if (!spectrumNavigationStates.contains(widget))
                spectrumNavigationStates.insert(widget, widget->isEnabled());
            widget->setEnabled(false);
        } else if (spectrumNavigationStates.contains(widget)) {
            widget->setEnabled(spectrumNavigationStates.take(widget));
        }
    }
}

void MainWindow::updateSpectrumSources()
{
    if (velocityDialog)
        velocityDialog->setSource(seisSrc.Sfile());
    seisScrl->clearSelectionRectangle();
    if (fkDialog)
        fkDialog->setSource(seisSrc.Sfile());
    if (frequencyDialog)
        frequencyDialog->setSource(seisSrc.Sfile());
}

void MainWindow::showVelocityPicking()
{
    auto file = seisSrc.Sfile();
    if (!file || !file->Active() || !ui->seisFrame->isVisible())
        return;
    if (!velocityDialog) {
        velocityDialog = new VelocityDialog(this);
        connect(velocityDialog, &VelocityDialog::armedChanged, this,
                &MainWindow::setVelocityInteraction);
        connect(velocityDialog, &VelocityDialog::overlayChanged, &seisView,
                QOverload<>::of(&QWidget::update));
    }
    velocityDialog->setSource(file);
    velocityDialog->show();
    velocityDialog->raise();
    velocityDialog->activateWindow();
    velocityDialog->setArmed(true);
}

void MainWindow::setVelocityInteraction(bool enabled)
{
    if (enabled && selectionOwner) {
        auto owner = selectionOwner;
        if (auto button = owner->findChild<QPushButton *>("fkSelect"))
            button->setChecked(false);
        setSpectrumSelection(owner, false);
    }
    if (enabled)
        seisScrl->setZoomW(0);
    setAnalysisNavigationLocked(enabled);
    if (enabled) {
        seisView.setCursor(Qt::CrossCursor);
        seisScrl->viewport()->setCursor(Qt::CrossCursor);
    } else {
        seisView.unsetCursor();
        seisScrl->viewport()->unsetCursor();
    }
}

void MainWindow::paintVelocityOverlay(QPainter &painter)
{
    if (!velocityDialog || !velocityDialog->hasCurves() || !seisSrc.Sfile())
        return;
    const QRect visible = seisScrl->viewport()
                              ->rect()
                              .translated(-seisView.pos())
                              .intersected(seisView.rect());
    if (visible.isEmpty())
        return;
    const int from = qMax(
        0, int(std::floor(qMin(seisSrc.Tx(seisSct.pix2x(visible.left())),
                               seisSrc.Tx(seisSct.pix2x(visible.right()))))) -
               1);
    const int to =
        qMin(seisSrc.Nt() - 1,
             int(std::ceil(qMax(seisSrc.Tx(seisSct.pix2x(visible.left())),
                                seisSrc.Tx(seisSct.pix2x(visible.right()))))) +
                 1);
    velocityDialog->requestGeometry(from, to, qMax(1, visible.width()));
    velocityDialog->paintOverlay(
        painter, visible, from, to,
        [this](int trace, double ms) {
            return QPointF(seisSct.x2fpix(seisSrc.Tp(trace)),
                           seisSct.y2fpix(ms / 1000));
        },
        ui->ckDly->isChecked());
}
