// dialogs.h —— 各对话框（NewGameDlg / AddPlayerDialog / CFileIssueDlg / SelectDlg / ViewResultDialog）
#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;
class QTableWidget;
class CDayInfo;

// ---------------------------------------------------------------------------
// NewGameDlg —— 新建比赛
// ---------------------------------------------------------------------------
class NewGameDlg : public QDialog {
    Q_OBJECT
public:
    explicit NewGameDlg(QWidget* parent = nullptr);
    QString home() const;
    QString title() const;

private:
    QLineEdit* m_home = nullptr;
    QLineEdit* m_title = nullptr;
};

// ---------------------------------------------------------------------------
// AddPlayerDialog —— 添加选手
// ---------------------------------------------------------------------------
class AddPlayerDialog : public QDialog {
    Q_OBJECT
public:
    explicit AddPlayerDialog(QWidget* parent = nullptr);
    QString playerId() const;
    QString playerName() const;
    QString team() const;

private:
    QLineEdit* m_id = nullptr;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_team = nullptr;
};

// ---------------------------------------------------------------------------
// CFileIssueDlg —— 下发文件
// ---------------------------------------------------------------------------
class CFileIssueDlg : public QDialog {
    Q_OBJECT
public:
    explicit CFileIssueDlg(QWidget* parent = nullptr);
    QString sourceFile() const;
    QString targetDir() const;

private:
    QLineEdit* m_src = nullptr;
    QLineEdit* m_dst = nullptr;
};

// ---------------------------------------------------------------------------
// SelectDlg —— 通用选择
// ---------------------------------------------------------------------------
class SelectDlg : public QDialog {
    Q_OBJECT
public:
    explicit SelectDlg(const QStringList& items, QWidget* parent = nullptr);
    QString selected() const;

private:
    QTableWidget* m_table = nullptr;
};

// ---------------------------------------------------------------------------
// ViewResultDialog —— 查看成绩
// ---------------------------------------------------------------------------
class ViewResultDialog : public QDialog {
    Q_OBJECT
public:
    ViewResultDialog(const QString& home, CDayInfo* day, int idx,
                     QWidget* parent = nullptr);

private:
    QTableWidget* m_table = nullptr;
};
