// thread.cpp —— 评测线程（安全加固版）
//
// 相对还原版的差异：
//   V-22/V-25 清理命令注入 : gotoDir 不再调用 system("find ... | xargs unlink")，
//                           改为进程内逐个删除，不经过 shell，也不跟随符号链接；
//   V-33 路径穿越          : 切换目录前用 realpath 校验目标必须在选手根目录之下，
//                           选手名先做单分量校验；
//   与 core 层配合          : TaskTest 内部已改为 execvp/进程内复制。
#include "thread.h"
#include "core.h"
#include "setupinfo.h"
#include "stat.h"
#include "secutil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <cstdio>
#include <cstring>
#include <unistd.h>

MyThread::MyThread(CSetupInfo* setup, MyStat* stat, QObject* parent)
    : QThread(parent), m_setup(setup), m_stat(stat) {}

void MyThread::run()
{
    bool allOk = true;
    for (int i = 0; i < m_players.size() && !m_stop; ++i) {
        emit startEvalPlayer(i);
        bool ok = false;
        evalPlayer(m_players[i], 0, &ok);
        emit endEvalPlayer(i, ok);
        if (!ok) allOk = false;
    }
    emit evalComplete(allOk);
}

// 0x66440 —— 原版：chdir + system("find -name \"*\"|xargs -l1 unlink;")
//
// 安全版：
//   1) 目标目录必须位于 root 之下（realpath 前缀校验，防 ../ 与符号链接逃逸）；
//   2) 清理改为 QDir 遍历删除，不经过 shell（消除文件名注入与任意删除）；
//   3) 删除时不跟随符号链接，只删条目本身。
bool MyThread::gotoDir(const QString& dir, const QString& root)
{
    if (dir.isEmpty() || root.isEmpty())
        return false;

    const QByteArray dba = dir.toLocal8Bit();
    const QByteArray rba = root.toLocal8Bit();
    if (!path_within(dba.constData(), rba.constData()))
        return false;

    if (::chdir(dba.constData()) != 0)
        return false;

    QDir wd(QString::fromLocal8Bit(dba.constData()));
    wd.setFilter(QDir::AllEntries | QDir::Hidden | QDir::System |
                 QDir::NoDotAndDotDot);
    const QFileInfoList entries = wd.entryInfoList();
    for (const QFileInfo& fi : entries) {
        if (fi.isSymLink() || !fi.isDir()) {
            QFile::remove(fi.absoluteFilePath());
        } else {
            // 子目录：仅删空目录（与原版 unlink/rm 语义接近，但不递归删用户数据）
            wd.rmdir(fi.fileName());
        }
    }
    return true;
}

// 0x64520 —— 逐题评测
bool MyThread::evalPlayer(const QString& player, int day, bool* ok)
{
    if (ok) *ok = false;
    if (!m_setup || !m_day) return false;

    // 选手名必须是单一路径分量（防 ../../etc 之类穿越）
    const QByteArray pba = player.toLocal8Bit();
    if (!safe_path_component(pba.constData(), 128))
        return false;

    const QString home = m_day->getHome();
    if (home.isEmpty())
        return false;

    // 用 QDir 安全拼接，而不是手写 "%1/%2"
    QDir root(home);
    const QString work = root.absoluteFilePath(player);

    QDir().mkpath(work);
    if (!gotoDir(work, home))
        return false;

    bool allOk = true;
    for (int i = 0; i < m_day->getTaskNum(); ++i) {
        CTaskInfo* t = m_day->getTaskInfo(i);
        if (!t) continue;

        CTaskInfoC c;
        c.home = t->getHome().toStdString();
        c.taskname = t->getTaskname().toStdString();
        c.plugname = t->getPlugname().toStdString();
        c.timelimit = (float)t->getTimelimit();
        c.memlimit = t->getMemlimit();
        c.samplenum = t->getSamplenum();

        int total = 0;
        FILE* log = nullptr;
        int rc = TaskTest(&c, log, &total);
        const bool okTask = (rc >= 0);

        if (m_stat) {
            auto ps = m_stat->getPlayerStat(player);
            TaskResult r;
            r.taskname = t->getTaskname();
            r.score = total;
            r.solved = okTask;
            ps.setTask(t->getTaskname(), r);
            m_stat->players()[player] = ps;
        }

        emit evalOneTaskComplete(player, i, total, okTask);
        if (!okTask) allOk = false;
    }

    if (ok) *ok = allOk;
    return allOk;
}
