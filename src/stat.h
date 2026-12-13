// stat.h —— 统计模块（MyStat / PlayerStat / TeamStat）
// 依据原版符号：
//   MyStat::getPlayerStat/getMinTime/getSampleMax/importResult
//   PlayerStat::setAllTask/getTotal/getTask/adjustScore
//   TeamStat::getScores/getAverage/getMax/getMin
#pragma once

#include <QString>
#include <QList>
#include <QMap>
#include "types.h"

class CSetupInfo;

// ---------------------------------------------------------------------------
// PlayerStat —— 单个选手的全部题目结果
// ---------------------------------------------------------------------------
class PlayerStat {
public:
    PlayerStat() = default;
    PlayerStat(const QString& id, const QString& name, CSetupInfo* setup);

    QString getID() const { return m_id; }
    QString getName() const { return m_name; }

    void setTask(const QString& name, const TaskResult& r) { m_tasks[name] = r; }
    TaskResult getTask(const QString& name) const { return m_tasks.value(name); }

    int  getTotal() const;
    int  getTotal(int day) const;
    int  getTotal(const QString& task) const;

    int  getWritten() const { return m_written; }
    void setWritten(int w) { m_written = w; }

    void setAllTask();       // 0x5f640：从 .result 文件汇总
    void adjustScore();      // 分数修正

    QMap<QString, TaskResult>& tasks() { return m_tasks; }

private:
    QString m_id;
    QString m_name;
    CSetupInfo* m_setup = nullptr;
    QMap<QString, TaskResult> m_tasks;
    int m_written = 0;
};

// ---------------------------------------------------------------------------
// MyStat —— 全体选手统计
// ---------------------------------------------------------------------------
class MyStat {
public:
    MyStat() = default;
    explicit MyStat(CSetupInfo* setup) : m_setup(setup) {}

    PlayerStat getPlayerStat(const QString& name);   // 0x?：不存在则创建
    bool playerExists(const QString& name) const;

    int getMinTime(const QString& task, int day) const;
    int getEqualTime(const QString& task, int day) const;
    int getSampleMax(const QString& task, int day) const;
    int getSampleEqual(const QString& task, int day) const;
    int getEqualSolveTime(const QString& task, int day) const;

    bool importResult(const QString& path);   // 导入 .result
    bool importWritten(const QString& path);
    void markPlayer(const QString& name);

    QMap<QString, PlayerStat>& players() { return m_players; }
    void clear() { m_players.clear(); }

private:
    CSetupInfo* m_setup = nullptr;
    QMap<QString, PlayerStat> m_players;
};

// ---------------------------------------------------------------------------
// TeamStat —— 队伍统计
// ---------------------------------------------------------------------------
class TeamStat {
public:
    TeamStat() = default;
    explicit TeamStat(CSetupInfo* setup) : m_setup(setup) {}

    void getScores();                        // 0x87fe0：按省/队聚合

    int getTotal(const QString& team) const;
    int getAverage(const QString& team) const;
    int getMax(const QString& team) const;
    int getMin(const QString& team) const;
    int getSelected(const QString& team, int idx) const;

    QMap<QString, TeamResult>& teams() { return m_teams; }

private:
    CSetupInfo* m_setup = nullptr;
    QMap<QString, TeamResult> m_teams;
};
