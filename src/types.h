// types.h —— 数据结构定义（依据原版符号表还原）
// 对应原程序中的 PlayerInfo / TeamInfo / TaskResult / TeamResult / ScoreTable 等
#pragma once

#include <QString>
#include <QList>
#include <QMap>

// ---------------------------------------------------------------------------
// 选手信息（PlayerInfo）
// ---------------------------------------------------------------------------
struct PlayerInfo {
    QString id;        // 编号
    QString name;      // 姓名
    QString team;      // 所属队伍
    int     grade = 0; // 年级
    PlayerInfo() = default;
    PlayerInfo(const QString& id_, const QString& name_)
        : id(id_), name(name_) {}
    PlayerInfo(const QString& id_, const QString& name_, const QString& team_)
        : id(id_), name(name_), team(team_) {}
};

// ---------------------------------------------------------------------------
// 队伍信息（TeamInfo）
// ---------------------------------------------------------------------------
struct TeamInfo {
    QString id;
    QString name;
    QList<PlayerInfo> players;
    TeamInfo() = default;
    TeamInfo(const QString& id_, const QString& name_) : id(id_), name(name_) {}
};

// ---------------------------------------------------------------------------
// 单题结果（TaskResult）
// ---------------------------------------------------------------------------
struct TaskResult {
    QString taskname;      // 题目名
    int     score = 0;     // 得分
    float   time = 0.0f;   // 用时（秒）
    bool    solved = false;
    bool    written = false;
    QString status;        // 判分消息（来自 score 文件第一行）
    TaskResult() = default;
    void addScore(int s) { score += s; }
};

// ---------------------------------------------------------------------------
// 单日结果（DayResult）
// ---------------------------------------------------------------------------
struct DayResult {
    QString dayname;
    QMap<QString, TaskResult> tasks;   // key = 题目名
};

// ---------------------------------------------------------------------------
// 队伍汇总（TeamResult）
// ---------------------------------------------------------------------------
struct TeamResult {
    QString team;
    int     total = 0;
    QList<TaskResult> tasks;
    void addScore(int s) { total += s; }
};

// ---------------------------------------------------------------------------
// 报表用的成绩表（ScoreTable）
// ---------------------------------------------------------------------------
struct ScoreTable {
    QStringList headers;                 // 表头
    QList<QStringList> rows;             // 行数据
    QList<int> rowScores;                // 每行总分
    QString title;
    QString subTitle;
    QString footer;
};

// ---------------------------------------------------------------------------
// 评测状态码（与原程序一致）
// ---------------------------------------------------------------------------
enum ArbStatus {
    ARB_OK           = 0,
    ARB_COMPILE_OK   = 100,
    ARB_COMPILE_FAIL = -101,
    ARB_TIMEOUT      = -103,
    ARB_SYSERR       = -106,
    ARB_MLE          = -108,
};
