// dialogs.cpp —— 对话框实现
#include "dialogs.h"
#include "setupinfo.h"

#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QFileDialog>
#include <QTextStream>
#include <QFile>
#include <QDir>

// ---------------------------------------------------------------------------
// NewGameDlg
// ---------------------------------------------------------------------------
NewGameDlg::NewGameDlg(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("新建比赛"));
    m_home = new QLineEdit(QDir::homePath(), this);
    m_title = new QLineEdit(QStringLiteral("NOI 比赛"), this);

    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("比赛目录"), m_home);
    form->addRow(QStringLiteral("标题"), m_title);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(box);
}

QString NewGameDlg::home() const { return m_home->text().trimmed(); }
QString NewGameDlg::title() const { return m_title->text().trimmed(); }

// ---------------------------------------------------------------------------
// AddPlayerDialog
// ---------------------------------------------------------------------------
AddPlayerDialog::AddPlayerDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("添加选手"));
    m_id = new QLineEdit(this);
    m_name = new QLineEdit(this);
    m_team = new QLineEdit(this);

    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("编号"), m_id);
    form->addRow(QStringLiteral("姓名"), m_name);
    form->addRow(QStringLiteral("队伍"), m_team);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(box);
}

QString AddPlayerDialog::playerId() const { return m_id->text().trimmed(); }
QString AddPlayerDialog::playerName() const { return m_name->text().trimmed(); }
QString AddPlayerDialog::team() const { return m_team->text().trimmed(); }

// ---------------------------------------------------------------------------
// CFileIssueDlg
// ---------------------------------------------------------------------------
CFileIssueDlg::CFileIssueDlg(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("下发文件"));
    m_src = new QLineEdit(this);
    m_dst = new QLineEdit(QDir::homePath(), this);

    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("源文件"), m_src);
    form->addRow(QStringLiteral("目标目录"), m_dst);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(box);
}

QString CFileIssueDlg::sourceFile() const { return m_src->text().trimmed(); }
QString CFileIssueDlg::targetDir() const { return m_dst->text().trimmed(); }

// ---------------------------------------------------------------------------
// SelectDlg
// ---------------------------------------------------------------------------
SelectDlg::SelectDlg(const QStringList& items, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("选择"));
    m_table = new QTableWidget(items.size(), 1, this);
    m_table->setHorizontalHeaderLabels(QStringList() << QStringLiteral("名称"));
    m_table->horizontalHeader()->setStretchLastSection(true);
    for (int i = 0; i < items.size(); ++i)
        m_table->setItem(i, 0, new QTableWidgetItem(items[i]));

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* lay = new QVBoxLayout(this);
    lay->addWidget(m_table);
    lay->addWidget(box);
}

QString SelectDlg::selected() const
{
    const auto sel = m_table->selectedItems();
    return sel.isEmpty() ? QString() : sel.first()->text();
}

// ---------------------------------------------------------------------------
// ViewResultDialog
// ---------------------------------------------------------------------------
ViewResultDialog::ViewResultDialog(const QString& home, CDayInfo* day, int idx,
                                   QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("查看成绩"));
    resize(700, 480);

    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels(
        QStringList() << QStringLiteral("选手") << QStringLiteral("题目")
                      << QStringLiteral("分数"));
    m_table->horizontalHeader()->setStretchLastSection(true);

    if (day) {
        const QString dir = day->getHome() + "/result";
        QDir d(dir);
        int row = 0;
        for (const QString& f : d.entryList(QStringList() << "*.result", QDir::Files)) {
            QFile file(d.filePath(f));
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            QTextStream in(&file);
            in.setCodec("GBK");
            const QString line = in.readLine();
            if (line.startsWith('{')) {
                const int sp = line.lastIndexOf(' ');
                m_table->insertRow(row);
                m_table->setItem(row, 0, new QTableWidgetItem(line.mid(1, sp - 1)));
                m_table->setItem(row, 1, new QTableWidgetItem(day->getDayname()));
                m_table->setItem(row, 2, new QTableWidgetItem(line.mid(sp + 1)));
                ++row;
            }
        }
    }
    (void)home;
    (void)idx;

    auto* lay = new QVBoxLayout(this);
    lay->addWidget(m_table);
}
