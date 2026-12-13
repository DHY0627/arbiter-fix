// setupinfo.cpp —— 配置/题包读写实现
// 格式依据原版 loadSetupInfo / loadDayInfo / loadTaskInfo 的 QTextStream 解析
#include "setupinfo.h"
#include <QFile>
#include <QTextStream>
#include <QDir>

// ---------------------------------------------------------------------------
// 安全校验：名字作为单一路径分量使用（选手目录名、任务名、filter 名），
// 拒绝空串、超长、路径分隔符与控制字符，防路径穿越与命令注入（V-33）。
// ---------------------------------------------------------------------------
static bool valid_component(const QString& s, int maxlen)
{
    if (s.isEmpty() || s.size() > maxlen)
        return false;
    for (const QChar& c : s) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f) return false;
        if (u == '/' || u == '\\') return false;
    }
    if (s == QLatin1String(".") || s == QLatin1String(".."))
        return false;
    return true;
}

// ---------------------------------------------------------------------------
// CTaskInfo
// ---------------------------------------------------------------------------
bool CTaskInfo::loadTaskInfo(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString k = line.left(eq).trimmed();
        const QString v = line.mid(eq + 1).trimmed();
        if (k.compare("taskname", Qt::CaseInsensitive) == 0)      m_taskname = v;
        else if (k.compare("plugname", Qt::CaseInsensitive) == 0) m_plugname = v;
        else if (k.compare("timelimit", Qt::CaseInsensitive) == 0) m_timelimit = v.toInt();
        else if (k.compare("memlimit", Qt::CaseInsensitive) == 0)  m_memlimit = v.toInt();
        else if (k.compare("samplenum", Qt::CaseInsensitive) == 0) m_samplenum = v.toInt();
        else if (k.compare("taskindex", Qt::CaseInsensitive) == 0) m_taskindex = v.toInt();
        else if (k.compare("ccl", Qt::CaseInsensitive) == 0) {
            m_ccl = v.split(',', QString::SkipEmptyParts);
            m_cclnum = m_ccl.size();
        }
    }
    // 任务名与 filter 名会拼进文件路径/命令，必须校验
    if (!m_taskname.isEmpty() && !valid_component(m_taskname, 64))
        return false;
    if (!m_plugname.isEmpty() && !valid_component(m_plugname, 64))
        return false;
    for (const QString& src : m_ccl)
        if (!valid_component(src, 128))
            return false;
    return true;
}

bool CTaskInfo::saveTaskInfo(const QString& path) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;
    QTextStream out(&f);
    out.setCodec("GBK");
    out << "taskname=" << m_taskname << "\n"
        << "plugname=" << m_plugname << "\n"
        << "timelimit=" << m_timelimit << "\n"
        << "memlimit=" << m_memlimit << "\n"
        << "samplenum=" << m_samplenum << "\n"
        << "taskindex=" << m_taskindex << "\n";
    return true;
}

// ---------------------------------------------------------------------------
// CDayInfo
// ---------------------------------------------------------------------------
CTaskInfo* CDayInfo::getTaskInfo(const QString& name)
{
    for (CTaskInfo* t : m_tasks)
        if (t && t->getTaskname() == name)
            return t;
    return nullptr;
}

void CDayInfo::setTaskInfo(int i, CTaskInfo* t)
{
    while (m_tasks.size() <= i)
        m_tasks.append(nullptr);
    m_tasks[i] = t;
}

bool CDayInfo::loadDayInfo(const QString& path, int idx)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString k = line.left(eq).trimmed();
        const QString v = line.mid(eq + 1).trimmed();
        if (k.compare("dayname", Qt::CaseInsensitive) == 0)   m_dayname = v;
        else if (k.compare("basescore", Qt::CaseInsensitive) == 0) m_basescore = v.toInt();
        else if (k.compare("task", Qt::CaseInsensitive) == 0) {
            auto* t = new CTaskInfo(v);
            t->setHome(m_home);
            m_tasks.append(t);
        }
    }
    (void)idx;
    return true;
}

bool CDayInfo::saveDayInfo(const QString& path, int idx) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;
    QTextStream out(&f);
    out.setCodec("GBK");
    out << "dayname=" << m_dayname << "\n"
        << "basescore=" << m_basescore << "\n";
    for (CTaskInfo* t : m_tasks)
        if (t) out << "task=" << t->getTaskname() << "\n";
    (void)idx;
    return true;
}

// ---------------------------------------------------------------------------
// CPlayerInfo
// ---------------------------------------------------------------------------
bool CPlayerInfo::loadPlayerInfo(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    m_players.clear();
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        // 原版用 section 解析，格式：编号,姓名,队伍
        const QStringList parts = line.split(',');
        if (parts.size() >= 2) {
            const QString id = parts[0].trimmed();
            const QString nm = parts[1].trimmed();
            const QString tm = parts.size() > 2 ? parts[2].trimmed() : QString();
            // 编号/姓名/队伍都会成为目录名或报表内容，非法行直接跳过
            if (!valid_component(id, 64) || !valid_component(nm, 64))
                continue;
            if (!tm.isEmpty() && !valid_component(tm, 64))
                continue;
            m_players.append(PlayerInfo(id, nm, tm));
        }
    }
    return true;
}

bool CPlayerInfo::loadTeamInfo(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    m_teams.clear();
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const QStringList parts = line.split(',');
        if (parts.size() >= 2) {
            const QString id = parts[0].trimmed();
            const QString nm = parts[1].trimmed();
            if (!valid_component(id, 64) || !valid_component(nm, 64))
                continue;
            m_teams.append(TeamInfo(id, nm));
        }
    }
    return true;
}

bool CPlayerInfo::savePlayerInfo(const QString& path) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;
    QTextStream out(&f);
    out.setCodec("GBK");
    for (const PlayerInfo& p : m_players)
        out << p.id << ',' << p.name << ',' << p.team << "\n";
    return true;
}

void CPlayerInfo::addPlayerInfo(const QString& id, const QString& name)
{
    m_players.append(PlayerInfo(id, name));
}

void CPlayerInfo::addTeamInfo(const QString& id, const QString& name)
{
    m_teams.append(TeamInfo(id, name));
}

PlayerInfo* CPlayerInfo::findPlayer(const QString& name)
{
    for (PlayerInfo& p : m_players)
        if (p.name == name || p.id == name)
            return &p;
    return nullptr;
}

TeamInfo* CPlayerInfo::findTeam(const QString& name)
{
    for (TeamInfo& t : m_teams)
        if (t.name == name || t.id == name)
            return &t;
    return nullptr;
}

// ---------------------------------------------------------------------------
// CSetupInfo
// ---------------------------------------------------------------------------
bool CSetupInfo::loadSetupInfo(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&f);
    in.setCodec("GBK");
    m_days.clear();
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString k = line.left(eq).trimmed();
        const QString v = line.mid(eq + 1).trimmed();
        if (k.compare("home", Qt::CaseInsensitive) == 0)      m_home = v;
        else if (k.compare("title", Qt::CaseInsensitive) == 0) m_title = v;
        else if (k.compare("day", Qt::CaseInsensitive) == 0) {
            auto* d = new CDayInfo(v);
            d->setHome(m_home + "/" + v);
            m_days.append(d);
        }
    }
    return true;
}

bool CSetupInfo::saveSetupInfo(const QString& path) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;
    QTextStream out(&f);
    out.setCodec("GBK");
    out << "home=" << m_home << "\n"
        << "title=" << m_title << "\n";
    for (CDayInfo* d : m_days)
        if (d) out << "day=" << d->getDayname() << "\n";
    return true;
}

bool CSetupInfo::saveSetupInfo() const
{
    return saveSetupInfo(m_home + "/setup.cfg");
}

void CSetupInfo::setDayInfo(int i, CDayInfo* d)
{
    while (m_days.size() <= i)
        m_days.append(nullptr);
    m_days[i] = d;
}

CDayInfo* CSetupInfo::getDayInfo(int i)
{
    return (i >= 0 && i < m_days.size()) ? m_days[i] : nullptr;
}

CDayInfo* CSetupInfo::getDayInfo(const QString& name)
{
    for (CDayInfo* d : m_days)
        if (d && d->getDayname() == name)
            return d;
    return nullptr;
}
