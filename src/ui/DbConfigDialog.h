#pragma once
// DbConfigDialog — 【工具 > 选项 > 数据库配置】统一配置对话框
//
// 同时编辑两类数据库连接：
//   * 图纸存储库（图档/模板，SQLite 或 MySQL）
//   * 协同工作库（认证/会话/版本/审计，MySQL）
//
// 配置通过 DbConfigManager 集中读写（~/SketchCAD/db_config.json），
// 对话框负责编辑与"测试连接"，点确定即原子落盘并发 configApplied()，
// MainWindow / 后端据此重连，实现"配置修改后同步生效"。

#include <QDialog>
#include <QString>

#include "core/DbConfigManager.h"

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLineEdit;
class QTabWidget;

namespace SketchCAD {

class DbConfigDialog : public QDialog {
    Q_OBJECT
public:
    explicit DbConfigDialog(QWidget* parent = nullptr);

    // 用 DbConfigManager 的当前配置预填两组表单
    void refresh();

signals:
    // 配置已保存；持有连接的模块应重连
    void configApplied();
    // 兼容旧签名（图纸库参数），供既有连接槽使用
    void configAccepted(const QString& driver, const QString& dbPath,
                        const QString& host, const QString& dbName,
                        const QString& user, const QString& pass, int port);

private slots:
    void onDrawingDriverChanged(int index);
    void onCollabDriverChanged(int index);
    void onBrowse();
    void onTestDrawing();
    void onTestCollab();
    void onAccepted();

private:
    struct Form {
        QComboBox* driver  = nullptr;
        QGroupBox* sqlite  = nullptr;
        QLineEdit* path    = nullptr;
        QGroupBox* mysql   = nullptr;
        QLineEdit* host    = nullptr;
        QLineEdit* port    = nullptr;
        QLineEdit* dbName  = nullptr;
        QLineEdit* user    = nullptr;
        QLineEdit* pass    = nullptr;
    };

    DbConnectionConfig configFromForm(const Form& form, bool enabled) const;

    QTabWidget* tabs_ = nullptr;
    Form drawing_;
    Form collab_;
    QCheckBox* collabEnabled_ = nullptr;
};

} // namespace SketchCAD
