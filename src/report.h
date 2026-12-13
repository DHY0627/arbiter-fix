// report.h —— 报表与打印（CPrintReport / CFinalPrint）
// 依据原版符号：
//   CPrintReport::setDayinfo/setPrintInfo/buildScoreTable/getScoreFromFile/print/prepare/drawBody/drawFoot
//   CFinalPrint::start/print/setTitle
#pragma once

#include <QString>
#include <QPrinter>
#include <QTableWidget>
#include "types.h"

class CDayInfo;

// ---------------------------------------------------------------------------
// CPrintReport —— 成绩报表生成（输出 PDF）
// ---------------------------------------------------------------------------
class CPrintReport {
public:
    CPrintReport() = default;

    void setDayinfo(CDayInfo* d) { m_day = d; }
    void setPrintInfo(const QString& title, const QString& sub,
                      const QString& footer, const QString& file);

    void buildScoreTable();                    // 0x?：汇总成绩
    bool getScoreFromFile(ScoreTable* t);      // 0x6ebd0：从 .result 读

    void prepare();
    void drawBody(int* page);
    void drawFoot(int* page, ScoreTable* t);
    void printItemEnd();

    bool print();                              // 生成 PDF

    ScoreTable& table() { return m_table; }

private:
    CDayInfo* m_day = nullptr;
    QString m_title;
    QString m_subTitle;
    QString m_footer;
    QString m_file;
    ScoreTable m_table;
};

// ---------------------------------------------------------------------------
// CFinalPrint —— 把 QTableWidget 内容打印/导出
// ---------------------------------------------------------------------------
class CFinalPrint {
public:
    CFinalPrint(QTableWidget* table, QWidget* parent = nullptr);
    ~CFinalPrint();

    void setTitle(const QString& t) { m_title = t; }
    void start();
    void print();

private:
    QTableWidget* m_table = nullptr;
    QWidget* m_parent = nullptr;
    QString m_title;
    QPrinter* m_printer = nullptr;
};
