#include "MySQLClient.h"

#include <QLibrary>
#include <QCoreApplication>
#include <QFile>
#include <QDebug>

// ---------------------------------------------------------------------------
// MySQL C API 动态符号表（仅本实现所需的子集）
// ---------------------------------------------------------------------------
namespace {

// MySQL 不透明类型在前端以 void* 表示，避免引入 C 头文件。
using MySqlHandle = void*;
using MySqlResult = void*;
using MySqlRow = char**;

extern "C" {
struct MyRealFuncs;   // 前向声明不用；函数指针类型直接 typedef
}

using Fn_mysql_init = MySqlHandle (*)(MySqlHandle);
using Fn_mysql_real_connect = MySqlHandle (*)(MySqlHandle, const char* host,
                                              const char* user, const char* passwd,
                                              const char* db, unsigned int port,
                                              const void* unixSocket,
                                              unsigned long clientFlag);
using Fn_mysql_query = int (*)(MySqlHandle, const char* q);
using Fn_mysql_store_result = MySqlResult (*)(MySqlHandle);
using Fn_mysql_fetch_row = MySqlRow (*)(MySqlResult);
using Fn_mysql_fetch_lengths = unsigned long* (*)(MySqlResult);
using Fn_mysql_num_fields = unsigned int (*)(MySqlResult);
using Fn_mysql_num_rows = unsigned long long (*)(MySqlResult);
using Fn_mysql_free_result = void (*)(MySqlResult);
using Fn_mysql_error = const char* (*)(MySqlHandle);
using Fn_mysql_close = void (*)(MySqlHandle);
using Fn_mysql_real_escape_string = unsigned long (*)(MySqlHandle, char* to,
                                                      const char* from,
                                                      unsigned long length);
using Fn_mysql_set_character_set = int (*)(MySqlHandle, const char* csname);
using Fn_mysql_ping = int (*)(MySqlHandle);

struct Api {
    Fn_mysql_init               init = nullptr;
    Fn_mysql_real_connect       realConnect = nullptr;
    Fn_mysql_query              query = nullptr;
    Fn_mysql_store_result       storeResult = nullptr;
    Fn_mysql_fetch_row          fetchRow = nullptr;
    Fn_mysql_fetch_lengths      fetchLengths = nullptr;
    Fn_mysql_num_fields         numFields = nullptr;
    Fn_mysql_num_rows           numRows = nullptr;
    Fn_mysql_free_result        freeResult = nullptr;
    Fn_mysql_error              error = nullptr;
    Fn_mysql_close              close = nullptr;
    Fn_mysql_real_escape_string realEscapeString = nullptr;
    Fn_mysql_set_character_set  setCharacterSet = nullptr;
    Fn_mysql_ping               ping = nullptr;

    bool complete() const {
        return init && realConnect && query && storeResult && fetchRow &&
               fetchLengths && numFields && numRows && freeResult && error &&
               close && realEscapeString && setCharacterSet && ping;
    }
};

Api& api() {
    static Api s_api;
    return s_api;
}

// 候选 libmysql.dll 位置：MySQL Server 9.6/8.0 安装目录、程序目录、sqldrivers/。
QStringList libmysqlCandidates() {
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << appDir + QStringLiteral("/libmysql.dll")
               << appDir + QStringLiteral("/sqldrivers/libmysql.dll")
               << QStringLiteral("C:/Program Files/MySQL/MySQL Server 9.6/lib/libmysql.dll")
               << QStringLiteral("C:/Program Files/MySQL/MySQL Server 8.0/lib/libmysql.dll")
               << QStringLiteral("C:/Program Files/MySQL/MySQL Server 9.6/bin/libmysql.dll")
               << QStringLiteral("libmysql.dll");   // 交给系统 PATH 搜索
    return candidates;
}

}  // namespace

// ---------------------------------------------------------------------------
// MySQLClient
// ---------------------------------------------------------------------------

MySQLClient& MySQLClient::instance() {
    static MySQLClient s_instance;
    return s_instance;
}

MySQLClient::~MySQLClient() {
    close();
}

bool MySQLClient::loadLibrary(QString* err) {
    if (api().complete()) return true;   // 已解析过符号

    for (const QString& candidate : libmysqlCandidates()) {
        if (candidate != QStringLiteral("libmysql.dll") && !QFile::exists(candidate)) continue;
        QLibrary* lib = new QLibrary(candidate);
        if (!lib->load()) {
            const QString reason = lib->errorString();
            lib->deleteLater();
            if (err && candidate != QStringLiteral("libmysql.dll")) {
                *err = QStringLiteral("load %1 failed: %2").arg(candidate, reason);
            }
            continue;
        }
        lib_ = lib;

        Api& a = api();
        a.init             = reinterpret_cast<Fn_mysql_init>(lib->resolve("mysql_init"));
        a.realConnect      = reinterpret_cast<Fn_mysql_real_connect>(lib->resolve("mysql_real_connect"));
        a.query            = reinterpret_cast<Fn_mysql_query>(lib->resolve("mysql_query"));
        a.storeResult      = reinterpret_cast<Fn_mysql_store_result>(lib->resolve("mysql_store_result"));
        a.fetchRow         = reinterpret_cast<Fn_mysql_fetch_row>(lib->resolve("mysql_fetch_row"));
        a.fetchLengths     = reinterpret_cast<Fn_mysql_fetch_lengths>(lib->resolve("mysql_fetch_lengths"));
        a.numFields        = reinterpret_cast<Fn_mysql_num_fields>(lib->resolve("mysql_num_fields"));
        a.numRows          = reinterpret_cast<Fn_mysql_num_rows>(lib->resolve("mysql_num_rows"));
        a.freeResult       = reinterpret_cast<Fn_mysql_free_result>(lib->resolve("mysql_free_result"));
        a.error            = reinterpret_cast<Fn_mysql_error>(lib->resolve("mysql_error"));
        a.close            = reinterpret_cast<Fn_mysql_close>(lib->resolve("mysql_close"));
        a.realEscapeString = reinterpret_cast<Fn_mysql_real_escape_string>(lib->resolve("mysql_real_escape_string"));
        a.setCharacterSet  = reinterpret_cast<Fn_mysql_set_character_set>(lib->resolve("mysql_set_character_set"));
        a.ping             = reinterpret_cast<Fn_mysql_ping>(lib->resolve("mysql_ping"));

        if (!a.complete()) {
            if (err) *err = QStringLiteral("libmysql.dll resolved from %1 but symbols incomplete")
                                .arg(lib->fileName());
            a = Api{};
            lib->unload();
            delete lib;
            lib_ = nullptr;
            continue;
        }
        lastError_.clear();
        return true;
    }
    if (err && err->isEmpty()) {
        *err = QStringLiteral("libmysql.dll not found (searched program dir, sqldrivers/, "
                              "MySQL Server 9.6/8.0 install dirs and PATH)");
    }
    return false;
}

void MySQLClient::recordError(const QString& context) {
    const Api& a = api();
    QString detail;
    if (a.error && conn_) {
        detail = QString::fromUtf8(a.error(static_cast<MySqlHandle>(conn_)));
    }
    lastError_ = detail.isEmpty() ? context : QStringLiteral("%1: %2").arg(context, detail);
    qWarning() << "[MySQLClient]" << lastError_;
}

bool MySQLClient::open(const QString& host, int port, const QString& dbName,
                       const QString& user, const QString& pass, QString* err) {
    close();
    if (!loadLibrary(err)) {
        return false;
    }
    const Api& a = api();

    conn_ = a.init(nullptr);
    if (!conn_) {
        if (err) *err = QStringLiteral("mysql_init failed");
        return false;
    }
    a.setCharacterSet(static_cast<MySqlHandle>(conn_), "utf8mb4");

    const QByteArray hostBytes = (host.isEmpty() ? QStringLiteral("localhost") : host).toUtf8();
    const QByteArray dbBytes   = dbName.toUtf8();
    const QByteArray userBytes = user.toUtf8();
    const QByteArray passBytes = pass.toUtf8();

    MySqlHandle connected = a.realConnect(
        static_cast<MySqlHandle>(conn_),
        hostBytes.constData(), userBytes.constData(), passBytes.constData(),
        dbBytes.constData(), static_cast<unsigned int>(port),
        nullptr, 0);
    if (!connected) {
        recordError(QStringLiteral("mysql_real_connect(%1:%2/%3)")
                        .arg(host).arg(port).arg(dbName));
        if (err && err->isEmpty()) *err = lastError_;
        a.close(static_cast<MySqlHandle>(conn_));
        conn_ = nullptr;
        connected_ = false;
        return false;
    }
    connected_ = true;
    lastError_.clear();
    return true;
}

void MySQLClient::close() {
    const Api& a = api();
    if (conn_ && a.close) {
        a.close(static_cast<MySqlHandle>(conn_));
    }
    conn_ = nullptr;
    connected_ = false;
    // 注意：不卸载 QLibrary（进程生命周期内复用已加载模块）。
}

bool MySQLClient::exec(const QString& sql, QString* err) {
    if (!connected_) {
        if (err) *err = QStringLiteral("not connected");
        return false;
    }
    const Api& a = api();
    const QByteArray sqlBytes = sql.toUtf8();
    if (a.query(static_cast<MySqlHandle>(conn_), sqlBytes.constData()) != 0) {
        recordError(QStringLiteral("exec failed"));
        if (err && err->isEmpty()) *err = lastError_;
        return false;
    }
    // 吞掉可能的结果集（INSERT ... SELECT 等语句），防止下一查询串扰。
    if (MySqlResult res = a.storeResult(static_cast<MySqlHandle>(conn_))) {
        a.freeResult(res);
    }
    return true;
}

QVector<QStringList> MySQLClient::query(const QString& sql, QString* err) {
    QVector<QStringList> rows;
    if (!connected_) {
        if (err) *err = QStringLiteral("not connected");
        return rows;
    }
    const Api& a = api();
    const QByteArray sqlBytes = sql.toUtf8();
    if (a.query(static_cast<MySqlHandle>(conn_), sqlBytes.constData()) != 0) {
        recordError(QStringLiteral("query failed"));
        if (err && err->isEmpty()) *err = lastError_;
        return rows;
    }
    MySqlResult res = a.storeResult(static_cast<MySqlHandle>(conn_));
    if (!res) {
        // 无结果集（非 SELECT）不算错误
        return rows;
    }
    const unsigned int fieldCount = a.numFields(res);
    while (MySqlRow row = a.fetchRow(res)) {
        const unsigned long* lengths = a.fetchLengths(res);
        QStringList cells;
        cells.reserve(static_cast<int>(fieldCount));
        for (unsigned int i = 0; i < fieldCount; ++i) {
            if (!row[i]) {
                cells.append(QString());
                continue;
            }
            const unsigned long len = lengths ? lengths[i] : 0;
            cells.append(QString::fromUtf8(row[i], static_cast<int>(len)));
        }
        rows.append(cells);
    }
    a.freeResult(res);
    return rows;
}

QString MySQLClient::queryScalar(const QString& sql) {
    const QVector<QStringList> rows = query(sql);
    if (rows.isEmpty() || rows.first().isEmpty()) return QString();
    return rows.first().first();
}

QString MySQLClient::escape(const QString& raw) {
    if (!connected_) return raw;
    const Api& a = api();
    const QByteArray bytes = raw.toUtf8();
    const unsigned long escapedLen = bytes.size() * 2 + 1;
    QByteArray out(static_cast<int>(escapedLen), '\0');
    const unsigned long realLen = a.realEscapeString(
        static_cast<MySqlHandle>(conn_), out.data(), bytes.constData(),
        static_cast<unsigned long>(bytes.size()));
    out.truncate(static_cast<int>(realLen));
    return QString::fromUtf8(out);
}
