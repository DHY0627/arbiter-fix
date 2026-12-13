// report.cpp —— 报表实现（简化版：结构与原版一致，绘制逻辑用 Qt 重写）
#include "report.h"
#include "setupinfo.h"
#include "stat.h"

#include <QFile>
#include <QTextStream>
#include <QPainter>
#include <QFileDialog>
#include <QDir>

void CPrintReport::setPrintInfo(const QString& title, const QString& sub,
                                const QString& footer, const QString& file)
{
    m_title = title;
    m_subTitle = sub;
    m_footer = footer;
    m_file = file;
}

// 0x6ebd0 —— 从 .result 读取成绩表
bool CPrintReport::getScoreFromFile(ScoreTable* t)
{
    if (!m_day || !t) return false;
    t->headers.clear();
    t->headers << QStringLiteral("选手") << QStringLiteral("总分");
    t->rows.clear();
    t->rowScores.clear();

    const QString dir = m_day->getHome() + "/result";
    QDir d(dir);
    for (const QString& f : d.entryList(QStringList() << "*.result", QDir::Files)) {
        QFile file(d.filePath(f));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        QTextStream in(&file);
        in.setCodec("GBK");
        const QString line = in.readLine();
        if (line.startsWith('{')) {
            const int sp = line.lastIndexOf(' ');
            if (sp > 0) {
                QStringList row;
                row << line.mid(1, sp - 1) << line.mid(sp + 1);
                t->rows << row;
                t->rowScores << line.mid(sp + 1).toInt();
            }
        }
    }
    return true;
}

void CPrintReport::buildScoreTable()
{
    getScoreFromFile(&m_table);
    m_table.title = m_title;
    m_table.subTitle = m_subTitle;
    m_table.footer = m_footer;
}

void CPrintReport::prepare() { buildScoreTable(); }
void CPrintReport::drawBody(int* page) { (void)page; }
void CPrintReport::drawFoot(int* page, ScoreTable* t) { (void)page; (void)t; }
void CPrintReport::printItemEnd() {}

// 生成 PDF（原版用 QPrinter + QPainter 绘制表格）
bool CPrintReport::print()
{
    if (m_file.isEmpty()) return false;
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(m_file);

    QPainter painter;
    if (!painter.begin(&printer)) return false;

    int y = 200;
    QFont f = painter.font();
    f.setPointSize(16);
    painter.setFont(f);
    painter.drawText(200, y, m_table.title);
    y += 300;

    f.setPointSize(10);
    painter.setFont(f);
    for (const QStringList& row : m_table.rows) {
        painter.drawText(200, y, row.join(QStringLiteral("    ")));
        y += 200;
    }
    painter.end();
    return true;
}

// ---------------------------------------------------------------------------
// CFinalPrint
// ---------------------------------------------------------------------------
CFinalPrint::CFinalPrint(QTableWidget* table, QWidget* parent)
    : m_table(table), m_parent(parent) {}

CFinalPrint::~CFinalPrint() { delete m_printer; }

void CFinalPrint::start()
{
    if (m_printer) return;
    m_printer = new QPrinter(QPrinter::HighResolution);
}

void CFinalPrint::print()
{
    if (!m_table) return;
    if (!m_printer) start();
    QString file = QFileDialog::getSaveFileName(
        m_parent, QStringLiteral("导出PDF"), QDir::homePath() + "/result.pdf",
        QStringLiteral("PDF (*.pdf)"));
    if (file.isEmpty()) return;
    m_printer->setOutputFormat(QPrinter::PdfFormat);
    m_printer->setOutputFileName(file);

    QPainter p;
    if (!p.begin(m_printer)) return;
    int y = 200;
    QFont f = p.font();
    f.setPointSize(14);
    p.setFont(f);
    p.drawText(200, y, m_title);
    y += 300;
    f.setPointSize(9);
    p.setFont(f);
    for (int r = 0; r < m_table->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < m_table->columnCount(); ++c) {
            auto* it = m_table->item(r, c);
            cells << (it ? it->text() : QString());
        }
        p.drawText(200, y, cells.join(QStringLiteral("  ")));
        y += 180;
        if (y > m_printer->pageRect().height() - 200) break;
    }
    p.end();
}
