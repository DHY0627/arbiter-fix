// setupinfo.h —— 配置与题包模型（CSetupInfo / CDayInfo / CTaskInfo / CPlayerInfo）
// 依据原版符号表与 loadSetupInfo(0x73940)/loadDayInfo/loadTaskInfo 的解析逻辑还原
#pragma once

#include <QString>
#include <QList>
#include <QMap>
#include "types.h"

// ---------------------------------------------------------------------------
// CTaskInfo —— 单道题目
// ---------------------------------------------------------------------------
class CTaskInfo {
public:
    CTaskInfo() = default;
    explicit CTaskInfo(const QString& name) : m_taskname(name) {}

    QString getTaskname() const { return m_taskname; }
    void    setTaskname(const QString& n) { m_taskname = n; }

    QString getPlugname() const { return m_plugname; }
    void    setPlugname(const QString& p) { m_plugname = p; }

    int  getTimelimit() const { return m_timelimit; }
    void setTimelimit(int t) { m_timelimit = t; }

    int  getMemlimit() const { return m_memlimit; }
    void setMemlimit(int m) { m_memlimit = m; }

    int  getSamplenum() const { return m_samplenum; }
    void setSamplenum(int s) { m_samplenum = s; }

    int  getTaskindex() const { return m_taskindex; }
    void setTaskindex(int i) { m_taskindex = i; }

    int  getCclnum() const { return m_cclnum; }
    QString getCcl(int i) const { return i >= 0 && i < m_ccl.size() ? m_ccl.at(i) : QString(); }

    QString getHome() const { return m_home; }
    void    setHome(const QString& h) { m_home = h; }

    // 0x?：从 <home>/<task>/task.cfg 读取
    bool loadTaskInfo(const QString& path);
    bool saveTaskInfo(const QString& path) const;

private:
    QString m_taskname;
    QString m_plugname = QStringLiteral("fulltext_e");
    QString m_home;
    int     m_timelimit = 1;
    int     m_memlimit = 256;
    int     m_samplenum = 0;
    int     m_taskindex = 0;
    int     m_cclnum = 0;
    QStringList m_ccl;
};

// ---------------------------------------------------------------------------
// CDayInfo —— 一天（一场比赛）
// ---------------------------------------------------------------------------
class CDayInfo {
public:
    CDayInfo() = default;
    explicit CDayInfo(const QString& name) : m_dayname(name) {}

    QString getDayname() const { return m_dayname; }
    void    setDayname(const QString& n) { m_dayname = n; }

    QString getHome() const { return m_home; }
    void    setHome(const QString& h) { m_home = h; }

    int  getTaskNum() const { return m_tasks.size(); }
    CTaskInfo* getTaskInfo(int i) { return (i >= 0 && i < m_tasks.size()) ? m_tasks[i] : nullptr; }
    CTaskInfo* getTaskInfo(const QString& name);
    void setTaskInfo(int i, CTaskInfo* t);
    void addTaskInfo(CTaskInfo* t) { m_tasks.append(t); }

    int  getBaseScore() const { return m_basescore; }
    void setBaseScore(int s) { m_basescore = s; }

    bool loadDayInfo(const QString& path, int idx);
    bool saveDayInfo(const QString& path, int idx) const;

private:
    QString m_dayname;
    QString m_home;
    int     m_basescore = 0;
    QList<CTaskInfo*> m_tasks;
};

// ---------------------------------------------------------------------------
// CPlayerInfo —— 选手与队伍名册
// ---------------------------------------------------------------------------
class CPlayerInfo {
public:
    CPlayerInfo() = default;

    bool loadPlayerInfo(const QString& path);
    bool loadTeamInfo(const QString& path);
    bool savePlayerInfo(const QString& path) const;

    QList<PlayerInfo>& getPlayerInfo() { return m_players; }
    QList<TeamInfo>&   getTeamInfo() { return m_teams; }

    void addPlayerInfo(const QString& id, const QString& name);
    void addPlayerInfo(const PlayerInfo& p) { m_players.append(p); }
    void addTeamInfo(const QString& id, const QString& name);
    void addTeamInfo(const TeamInfo& t) { m_teams.append(t); }
    void delTeamInfoAll() { m_teams.clear(); }
    void delPlayerInfoAll() { m_players.clear(); }

    PlayerInfo* findPlayer(const QString& name);
    TeamInfo*   findTeam(const QString& name);

private:
    QList<PlayerInfo> m_players;
    QList<TeamInfo>   m_teams;
};

// ---------------------------------------------------------------------------
// CSetupInfo —— 总配置（setup.cfg）
// ---------------------------------------------------------------------------
class CSetupInfo {
public:
    CSetupInfo() = default;

    QString getHome() const { return m_home; }
    void    setHome(const QString& h) { m_home = h; }

    // 0x73940 / 0x74180 / 0x74510
    bool loadSetupInfo(const QString& path);
    bool saveSetupInfo(const QString& path) const;
    bool saveSetupInfo() const;

    // 0x72dc0
    void setDayInfo(int i, CDayInfo* d);
    CDayInfo* getDayInfo(int i);
    CDayInfo* getDayInfo(const QString& name);
    QList<CDayInfo*>& getDayInfoAll() { return m_days; }

    CPlayerInfo* getPlayerInfo() { return &m_playerinfo; }
    CPlayerInfo& playerInfo() { return m_playerinfo; }

    int  getDayNum() const { return m_days.size(); }
    void addADay(CDayInfo* d) { m_days.append(d); }

    QString getTitle() const { return m_title; }
    void    setTitle(const QString& t) { m_title = t; }

private:
    QString m_home;
    QString m_title;
    QList<CDayInfo*> m_days;
    CPlayerInfo m_playerinfo;
};
