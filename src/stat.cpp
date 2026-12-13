// stat.cpp —— 统计实现
#include "stat.h"
#include "setupinfo.h"
#include <QFile>
#include <QTextStream>

// ---------------------------------------------------------------------------
// PlayerStat
// ---------------------------------------------------------------------------
PlayerStat::PlayerStat(const QString& id, const QString& name, CSetupInfo* setup)
    : m_id(id), m_name(name), m_setup(setup) {}

int PlayerStat::getTotal() const
{
    int s = 0;
    for (const TaskResult& r : m_tasks)
        s += r.score;
    return s;
}

int PlayerStat::getTotal(int day) const
{
    (void)day;
    return getTotal();
}

int PlayerStat::getTotal(const QString& task) const
{
    return m_tasks.value(task).score;
}

// 0x5f640：扫描 .result 文件汇总（原版用 sscanf("%d %d %f %s")）
void PlayerStat::setAllTask()
{
    if (!m_setup) return;
    for (CDayInfo* d : m_setup->getDayInfoAll()) {
        if (!d) continue;
        for (int i = 0; i < d->getTaskNum(); ++i) {
            CTaskInfo* t = d->getTaskInfo(i);
            if (!t) continue;
            QString path = QString("%1/%2/%3/%4.result")
                               .arg(d->getHome(), t->getTaskname(), m_name, m_name);
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            QTextStream in(&f);
            in.setCodec("GBK");
            TaskResult r;
            r.taskname = t->getTaskname();
            // 原版格式：{选手名 分数
            const QString line = in.readLine();
            if (line.startsWith('{')) {
                const int sp = line.lastIndexOf(' ');
                if (sp > 0) r.score = line.mid(sp + 1).toInt();
            }
            m_tasks[t->getTaskname()] = r;
        }
    }
}

void PlayerStat::adjustScore()
{
    for (auto it = m_tasks.begin(); it != m_tasks.end(); ++it) {
        if (it->score < 0) it->score = 0;
    }
}

// ---------------------------------------------------------------------------
// MyStat
// ---------------------------------------------------------------------------
bool MyStat::playerExists(const QString& name) const
{
    return m_players.contains(name);
}

PlayerStat MyStat::getPlayerStat(const QString& name)
{
    if (!m_players.contains(name))
        m_players.insert(name, PlayerStat(name, name, m_setup));
    return m_players.value(name);
}

int MyStat::getMinTime(const QString& task, int day) const
{
    (void)day;
    float best = -1;
    for (const PlayerStat& p : m_players) {
        TaskResult r = p.getTask(task);
        if (r.solved && (best < 0 || r.time < best))
            best = r.time;
    }
    return best < 0 ? 0 : (int)(best * 1000);
}

int MyStat::getEqualTime(const QString& task, int day) const { (void)task; (void)day; return 0; }
int MyStat::getSampleMax(const QString& task, int day) const { (void)task; (void)day; return 0; }
int MyStat::getSampleEqual(const QString& task, int day) const { (void)task; (void)day; return 0; }
int MyStat::getEqualSolveTime(const QString& task, int day) const { (void)task; (void)day; return 0; }

bool MyStat::importResult(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith('{')) {
            const int sp = line.lastIndexOf(' ');
            if (sp > 0) {
                const QString name = line.mid(1, sp - 1);
                const int score = line.mid(sp + 1).toInt();
                auto& p = m_players[name];
                p.setWritten(score);
            }
        }
    }
    return true;
}

bool MyStat::importWritten(const QString& path) { return importResult(path); }

void MyStat::markPlayer(const QString& name)
{
    if (!m_players.contains(name))
        m_players.insert(name, PlayerStat(name, name, m_setup));
}

// ---------------------------------------------------------------------------
// TeamStat
// ---------------------------------------------------------------------------
void TeamStat::getScores()
{
    m_teams.clear();
    if (!m_setup) return;
    CPlayerInfo* pi = m_setup->getPlayerInfo();
    if (!pi) return;
    for (const PlayerInfo& p : pi->getPlayerInfo()) {
        TeamResult& tr = m_teams[p.team];
        tr.team = p.team;
        tr.addScore(0);   // 实际分数由 MyStat 汇总后填入
    }
}

int TeamStat::getTotal(const QString& team) const
{
    return m_teams.value(team).total;
}

int TeamStat::getAverage(const QString& team) const
{
    const TeamResult tr = m_teams.value(team);
    return tr.tasks.isEmpty() ? 0 : tr.total / tr.tasks.size();
}

int TeamStat::getMax(const QString& team) const
{
    int mx = 0;
    for (const TaskResult& r : m_teams.value(team).tasks)
        if (r.score > mx) mx = r.score;
    return mx;
}

int TeamStat::getMin(const QString& team) const
{
    int mn = -1;
    for (const TaskResult& r : m_teams.value(team).tasks)
        if (mn < 0 || r.score < mn) mn = r.score;
    return mn < 0 ? 0 : mn;
}

int TeamStat::getSelected(const QString& team, int idx) const
{
    const auto t = m_teams.value(team).tasks;
    return (idx >= 0 && idx < t.size()) ? t[idx].score : 0;
}
