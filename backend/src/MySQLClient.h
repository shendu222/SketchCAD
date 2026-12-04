#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// MySQLClient — 运行时动态加载 libmysql.dll 的最小 MySQL C API 封装。
//
// 存在理由：Qt 官方 mingw 发行版不带 qsqlmysql 插件，无法用 QSqlDatabase(QMYSQL)。
// 本封装用 QLibrary 在运行时加载 MySQL Server 自带的 libmysql.dll，
// 只实现登录认证（users 表）与协同会话持久化（collab_sessions 表）所需的能力。
//
// 异常契约：
//  * libmysql.dll 缺失 / 服务器不可达 / SQL 出错 → open()/exec()/query() 返回 false
//    并置 lastError()，绝不抛异常、不崩溃；调用方据此优雅降级
//    （登录回落 JSON 测试用户，会话回落内存存储）。
//  * 单例：整个后端进程一个 MySQL 连接（与 DrawingDb 的 QSqlDatabase 连接互不影响）。
class MySQLClient {
public:
    static MySQLClient& instance();

    // 打开连接。已连接时先关闭再重连。host 为空时用 localhost。
    bool open(const QString& host, int port, const QString& dbName,
              const QString& user, const QString& pass, QString* err = nullptr);
    void close();
    bool isConnected() const { return connected_; }

    // 执行无结果集语句（CREATE / INSERT / UPDATE / DELETE）。
    bool exec(const QString& sql, QString* err = nullptr);
    // 执行查询并返回全部行（每行为按列拆分的字符串列表）。失败返回空列表。
    QVector<QStringList> query(const QString& sql, QString* err = nullptr);
    // 单值查询便捷：返回第一行第一列；无结果/失败返回空串。
    QString queryScalar(const QString& sql);

    // SQL 文本转义（mysql_real_escape_string），防注入。连接未打开时原样返回。
    QString escape(const QString& raw);

    QString lastError() const { return lastError_; }

private:
    MySQLClient() = default;
    ~MySQLClient();
    MySQLClient(const MySQLClient&) = delete;
    MySQLClient& operator=(const MySQLClient&) = delete;

    bool loadLibrary(QString* err);
    void recordError(const QString& context);

    void* lib_ = nullptr;        // QLibrary 实例（以 void* 存放，避免头文件引入）
    void* conn_ = nullptr;       // MYSQL*（不透明结构）
    bool connected_ = false;
    QString lastError_;
};
