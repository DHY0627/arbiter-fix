// mainwindow.cpp —— 主窗口实现
#include "mainwindow.h"
#include "setupinfo.h"
#include "stat.h"
#include "thread.h"
#include "report.h"
#include "dialogs.h"

#include <QTableWidget>
#include <QTreeWidget>
#include <QTabWidget>
#include <QComboBox>
#include <QLabel>
#include <QAction>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    m_setup = new CSetupInfo();
    m_stat = new MyStat(m_setup);
    m_team = new TeamStat(m_setup);
    m_thread = new MyThread(m_setup, m_stat, this);

    buildUi();
    buildMenus();
    init_tmap();

    connect(m_thread, &MyThread::evalOneTaskComplete, this,
            [this](const QString& p, int t, int s, bool ok) {
                Q_UNUSED(p); Q_UNUSED(t); Q_UNUSED(s); Q_UNUSED(ok);
                if (m_status) m_status->setText(QStringLiteral("评测中…"));
            });
    connect(m_thread, &MyThread::evalComplete, this, [this](bool ok) {
        if (m_status) m_status->setText(ok ? QStringLiteral("评测完成")
                                           : QStringLiteral("评测完成（有错误）"));
    });
}

MainWindow::~MainWindow()
{
    if (m_thread && m_thread->isRunning()) {
        m_thread->stop();
        m_thread->wait(3000);
    }
    delete m_thread;
    delete m_team;
    delete m_stat;
    delete m_setup;
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("Arbiter Local"));
    resize(1024, 700);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    m_tree = new QTreeWidget(splitter);
    m_tree->setHeaderLabel(QStringLiteral("比赛"));

    m_tabs = new QTabWidget(splitter);

    m_playerTable = new QTableWidget(0, 3, m_tabs);
    m_playerTable->setHorizontalHeaderLabels(
        QStringList() << QStringLiteral("编号") << QStringLiteral("姓名")
                      << QStringLiteral("队伍"));
    m_playerTable->horizontalHeader()->setStretchLastSection(true);

    m_scoreTable = new QTableWidget(0, 2, m_tabs);
    m_scoreTable->setHorizontalHeaderLabels(
        QStringList() << QStringLiteral("选手") << QStringLiteral("总分"));
    m_scoreTable->horizontalHeader()->setStretchLastSection(true);

    m_tabs->addTab(m_playerTable, QStringLiteral("选手"));
    m_tabs->addTab(m_scoreTable, QStringLiteral("成绩"));

    splitter->addWidget(m_tree);
    splitter->addWidget(m_tabs);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    m_dayBox = new QComboBox(this);
    m_status = new QLabel(QStringLiteral("就绪"), this);
    statusBar()->addPermanentWidget(m_dayBox);
    statusBar()->addWidget(m_status);
}

void MainWindow::buildMenus()
{
    auto* fileMenu = menuBar()->addMenu(QStringLiteral("文件"));
    m_actNew = fileMenu->addAction(QStringLiteral("新建比赛"), this, &MainWindow::newGameSlot);
    m_actOpen = fileMenu->addAction(QStringLiteral("打开配置"), this, &MainWindow::openSetupSlot);
    m_actSave = fileMenu->addAction(QStringLiteral("保存配置"), this, &MainWindow::saveSetupSlot);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("退出"), this, &QWidget::close);

    auto* evalMenu = menuBar()->addMenu(QStringLiteral("评测"));
    m_actEval = evalMenu->addAction(QStringLiteral("评测选中选手"), this,
                                    &MainWindow::evalSelectPlayersSlot);
    evalMenu->addAction(QStringLiteral("成绩统计"), this, &MainWindow::gradeStatPBSlot);

    auto* printMenu = menuBar()->addMenu(QStringLiteral("报表"));
    m_actPrint = printMenu->addAction(QStringLiteral("打印选中"), this,
                                      &MainWindow::printselectedSlot);
    printMenu->addAction(QStringLiteral("导出成绩"), this, &MainWindow::exportResultSlot);

    auto* playerMenu = menuBar()->addMenu(QStringLiteral("选手"));
    playerMenu->addAction(QStringLiteral("添加选手"), this, &MainWindow::addPlayerSlot);
    playerMenu->addAction(QStringLiteral("删除选手"), this, &MainWindow::delPlayerSlot);
    playerMenu->addAction(QStringLiteral("添加目录"), this, &MainWindow::adddir);

    auto* toolbar = addToolBar(QStringLiteral("主工具栏"));
    toolbar->addAction(m_actEval);
    toolbar->addAction(m_actPrint);
}

// 0x2a020 —— 初始化题号/省份映射
void MainWindow::init_tmap()
{
    // 原版为静态映射表，此处保留接口
}

// 0x93910 —— 原版：system("cp -rf <dir>/* ./")，目录名未加引号（命令注入）。
// 安全版：进程内递归复制，不经过 shell；只复制普通文件与子目录内容，
// 不跟随符号链接（防任意文件读取/覆盖）。
static bool copy_dir_contents(const QDir& from, const QDir& to, int depth = 0)
{
    if (depth > 16) return false;   // 防御性深度上限

    const QFileInfoList entries = from.entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    bool ok = true;
    for (const QFileInfo& fi : entries) {
        const QString dst = to.absoluteFilePath(fi.fileName());
        if (fi.isSymLink()) {
            continue;               // 不跟随符号链接
        } else if (fi.isDir()) {
            if (!to.mkpath(fi.fileName())) { ok = false; continue; }
            QDir sub(to.absoluteFilePath(fi.fileName()));
            if (!copy_dir_contents(QDir(fi.absoluteFilePath()), sub, depth + 1))
                ok = false;
        } else if (fi.isFile()) {
            QFile::remove(dst);
            if (!QFile::copy(fi.absoluteFilePath(), dst)) ok = false;
        }
    }
    return ok;
}

void MainWindow::adddir()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择目录"));
    if (dir.isEmpty()) return;

    const bool ok = copy_dir_contents(QDir(dir), QDir::current());
    statusBar()->showMessage(
        (ok ? QStringLiteral("已导入目录：") : QStringLiteral("导入部分失败：")) + dir,
        3000);
}

// 0x20350
void MainWindow::evalSelectPlayersSlot()
{
    if (m_thread->isRunning()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("评测正在进行中"));
        return;
    }
    QList<QString> names;
    const auto sel = m_playerTable->selectedItems();
    for (auto* it : sel)
        if (it->column() == 1) names << it->text();
    if (names.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在选手表中选择"));
        return;
    }
    m_thread->setDay(m_setup->getDayInfo(m_dayBox->currentIndex()));
    m_thread->setPlayers(names);
    m_thread->start();
}

// 0x7d840 —— 统计成绩并填表
void MainWindow::gradeStatPBSlot()
{
    m_scoreTable->setRowCount(0);
    const auto& players = m_stat->players();
    int row = 0;
    for (auto it = players.begin(); it != players.end(); ++it) {
        m_scoreTable->insertRow(row);
        m_scoreTable->setItem(row, 0, new QTableWidgetItem(it.key()));
        m_scoreTable->setItem(row, 1, new QTableWidgetItem(QString::number(it->getTotal())));
        ++row;
    }
    statusBar()->showMessage(QStringLiteral("统计完成"), 2000);
}

// 0x7be80
void MainWindow::printselectedSlot()
{
    CPrintReport rep;
    rep.setDayinfo(m_setup->getDayInfo(m_dayBox->currentIndex()));
    rep.setPrintInfo(QStringLiteral("成绩报表"), QString(), QString(),
                     QDir::homePath() + "/result.pdf");
    if (rep.print())
        statusBar()->showMessage(QStringLiteral("已导出 result.pdf"), 3000);
    else
        QMessageBox::warning(this, QStringLiteral("错误"),
                             QStringLiteral("导出失败"));
}

void MainWindow::showAllPlayerSlot()
{
    m_playerTable->setRowCount(0);
    CPlayerInfo* pi = m_setup->getPlayerInfo();
    if (!pi) return;
    int row = 0;
    for (const PlayerInfo& p : pi->getPlayerInfo()) {
        m_playerTable->insertRow(row);
        m_playerTable->setItem(row, 0, new QTableWidgetItem(p.id));
        m_playerTable->setItem(row, 1, new QTableWidgetItem(p.name));
        m_playerTable->setItem(row, 2, new QTableWidgetItem(p.team));
        ++row;
    }
}

void MainWindow::newGameSlot()
{
    NewGameDlg dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        m_setup->setHome(dlg.home());
        m_setup->setTitle(dlg.title());
        loadSetup(m_setup->getHome() + "/setup.cfg");
    }
}

void MainWindow::openSetupSlot()
{
    const QString f = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开配置"), QDir::homePath(),
        QStringLiteral("Setup (*.cfg)"));
    if (f.isEmpty()) return;
    m_setup->setHome(QFileInfo(f).absolutePath());
    loadSetup(f);
}

void MainWindow::saveSetupSlot()
{
    if (m_setup->saveSetupInfo())
        statusBar()->showMessage(QStringLiteral("配置已保存"), 2000);
}

void MainWindow::loadSetup(const QString& path)
{
    m_setup->loadSetupInfo(path);
    m_dayBox->clear();
    for (CDayInfo* d : m_setup->getDayInfoAll())
        if (d) m_dayBox->addItem(d->getDayname());
    showAllPlayerSlot();
}

void MainWindow::addPlayerSlot()
{
    AddPlayerDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        m_setup->getPlayerInfo()->addPlayerInfo(dlg.playerId(), dlg.playerName());
        showAllPlayerSlot();
    }
}

void MainWindow::delPlayerSlot()
{
    const auto sel = m_playerTable->selectedItems();
    if (sel.isEmpty()) return;
    m_playerTable->removeRow(sel.first()->row());
}

void MainWindow::importResultSlot()
{
    const QString f = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入成绩"), QDir::homePath(),
        QStringLiteral("Result (*.result)"));
    if (!f.isEmpty() && m_stat->importResult(f))
        gradeStatPBSlot();
}

void MainWindow::exportResultSlot() { printselectedSlot(); }

void MainWindow::viewResultSlot()
{
    ViewResultDialog dlg(m_setup->getHome(), m_setup->getDayInfo(0), 0, this);
    dlg.exec();
}
