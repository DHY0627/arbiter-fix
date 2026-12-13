// thread.h —— 评测线程（MyThread）
// 依据原版符号：
//   MyThread::run           0x66620
//   MyThread::evalPlayer    0x64520
//   MyThread::gotoDir       0x66440
//   MyThread::evalOneTaskComplete / startEvalPlayer / endEvalPlayer / evalComplete
#pragma once

#include <QThread>
#include <QString>
#include <QList>

class CSetupInfo;
class CDayInfo;
class MyStat;

class MyThread : public QThread {
    Q_OBJECT
public:
    MyThread(CSetupInfo* setup, MyStat* stat, QObject* parent = nullptr);

    void setDay(CDayInfo* d) { m_day = d; }
    void setPlayers(const QList<QString>& names) { m_players = names; }
    void stop() { m_stop = true; }

    void run() override;                                  // 0x66620

    // 0x64520：评测单个选手的所有题目
    bool evalPlayer(const QString& player, int day, bool* ok);

    // 0x66440：切换工作目录并清理（root 为选手根目录，用于越界校验）
    bool gotoDir(const QString& dir, const QString& root);

signals:
    void startEvalPlayer(int idx);
    void evalOneTaskComplete(const QString& player, int task, int score, bool ok);
    void endEvalPlayer(int idx, bool ok);
    void evalComplete(bool ok);

private:
    CSetupInfo* m_setup = nullptr;
    MyStat*     m_stat = nullptr;
    CDayInfo*   m_day = nullptr;
    QList<QString> m_players;
    bool m_stop = false;
};
