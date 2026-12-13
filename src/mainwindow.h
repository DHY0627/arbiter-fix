// mainwindow.h —— 主窗口（MainWindow，原版 165 个方法，此处还原关键部分）
#pragma once

#include <QMainWindow>
#include <QString>
#include <QList>

class QTableWidget;
class QTreeWidget;
class QTabWidget;
class QComboBox;
class QLabel;
class QAction;

class CSetupInfo;
class CDayInfo;
class MyStat;
class TeamStat;
class MyThread;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

public slots:
    // 0x20350
    void evalSelectPlayersSlot();
    // 0x93910：添加选手目录（原版含 system("cp ...") 命令拼接）
    void adddir();
    // 0x7d840：成绩统计
    void gradeStatPBSlot();
    // 0x7be80：打印选中
    void printselectedSlot();
    // 0x2a020：初始化映射表
    void init_tmap();
    // 0x1d7f0
    void showAllPlayerSlot();

    void newGameSlot();
    void openSetupSlot();
    void saveSetupSlot();
    void addPlayerSlot();
    void delPlayerSlot();
    void importResultSlot();
    void exportResultSlot();
    void viewResultSlot();

private:
    void buildUi();
    void buildMenus();
    void loadSetup(const QString& path);

    CSetupInfo* m_setup = nullptr;
    MyStat*     m_stat = nullptr;
    TeamStat*   m_team = nullptr;
    MyThread*   m_thread = nullptr;

    QTableWidget* m_playerTable = nullptr;
    QTableWidget* m_scoreTable = nullptr;
    QTreeWidget*  m_tree = nullptr;
    QTabWidget*   m_tabs = nullptr;
    QComboBox*    m_dayBox = nullptr;
    QLabel*       m_status = nullptr;

    QAction* m_actNew = nullptr;
    QAction* m_actOpen = nullptr;
    QAction* m_actSave = nullptr;
    QAction* m_actEval = nullptr;
    QAction* m_actPrint = nullptr;
};
