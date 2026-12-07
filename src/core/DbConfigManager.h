#pragma once

// DbConfigManager — 【工具 > 选项 > 数据库配置】的单一配置事实来源。
//
// 统一保存两类数据库连接参数：
//   * drawing：图纸存储库（图档/模板，QSqlDatabase 路径，DrawingDb 使用）
//   * collab ：协同工作库（认证 users / 会话 / 正式版本 / 审计，MySQLClient 使用）
//
// 设计约束（对应任务要求）：
//  1) 所有模块读取同一份配置，不再各自维护独立连接参数；
//  2) 兼容旧版扁平 db_config.json（单组 driver/host/...），读时提升为 drawing 段，
//     collab 段缺省时回退到 drawing 段，保证既有部署平滑升级；
//  3) 配置缺失/损坏时全部回落安全默认（drawing=SQLite 文件；collab=未启用），
//     不抛异常、不弹窗；
//  4) 写入后发出 changed() 信号，桌面端与后端均可据此重连，实现"修改后同步生效"。

#include <QObject>
#include <QString>

namespace SketchCAD {

struct DbConnectionConfig {
    QString driver   = QStringLiteral("QSQLITE");  // "QSQLITE" / "QMYSQL"
    QString dbPath;                                 // SQLite 文件（drawing 用）
    QString host;
    int     port     = 3306;
    QString dbName;
    QString user;
    QString pass;
    bool    enabled  = false;                       // collab 段：是否启用协同数据库

    bool operator==(const DbConnectionConfig& o) const {
        return driver == o.driver && dbPath == o.dbPath && host == o.host &&
               port == o.port && dbName == o.dbName && user == o.user &&
               pass == o.pass && enabled == o.enabled;
    }
    bool operator!=(const DbConnectionConfig& o) const { return !(*this == o); }
};

class DbConfigManager : public QObject {
    Q_OBJECT

public:
    static DbConfigManager* instance();

    static QString defaultConfigPath();   // ~/SketchCAD/db_config.json
    static QString defaultDrawingPath();  // ~/SketchCAD/sketchcad_drawings.db

    // 从统一配置加载（缺省/损坏返回 false 并置 lastError_，配置回落安全默认）。
    bool load();
    // 原子写回统一配置（QSaveFile）；成功后发 changed()。
    bool save();

    // 修改内存配置（不自动落盘，调用 save() 才生效并通知）。
    void setDrawing(const DbConnectionConfig& cfg);
    void setCollab(const DbConnectionConfig& cfg);

    const DbConnectionConfig& drawing() const { return drawing_; }
    const DbConnectionConfig& collab() const { return collab_; }

    // 兼容 DrawingDb 既有扁平 API：drawing 段的读写视图。
    QString driver() const { return drawing_.driver; }
    QString dbPath()  const { return drawing_.dbPath; }
    QString host()    const { return drawing_.host; }
    int     port()    const { return drawing_.port; }
    QString dbName()  const { return drawing_.dbName; }
    QString user()    const { return drawing_.user; }
    QString pass()    const { return drawing_.pass; }

    QString lastError() const { return lastError_; }

signals:
    // 配置已保存并重读；所有持有连接的模块应据此重连。
    void changed();

private:
    DbConfigManager() = default;
    ~DbConfigManager() = default;
    DbConfigManager(const DbConfigManager&) = delete;
    DbConfigManager& operator=(const DbConfigManager&) = delete;

    DbConnectionConfig drawing_;
    DbConnectionConfig collab_;
    QString lastError_;
};

} // namespace SketchCAD
