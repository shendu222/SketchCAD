#include "DbConfigManager.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace SketchCAD {

namespace {
QString jsonString(const QJsonObject& o, const char* key, const QString& fallback) {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isString() ? v.toString() : fallback;
}

int jsonInt(const QJsonObject& o, const char* key, int fallback) {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isDouble() ? v.toInt() : fallback;
}

bool jsonBool(const QJsonObject& o, const char* key, bool fallback) {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isBool() ? v.toBool() : fallback;
}

DbConnectionConfig readSection(const QJsonObject& o, DbConnectionConfig fallback) {
    DbConnectionConfig c = fallback;
    c.driver = jsonString(o, "driver", c.driver);
    if (c.driver != QStringLiteral("QSQLITE") && c.driver != QStringLiteral("QMYSQL"))
        c.driver = QStringLiteral("QSQLITE");
    c.dbPath = jsonString(o, "dbPath", c.dbPath);
    c.host   = jsonString(o, "host", c.host);
    c.port   = jsonInt(o, "port", c.port);
    c.dbName = jsonString(o, "dbName", c.dbName);
    c.user   = jsonString(o, "user", c.user);
    c.pass   = jsonString(o, "pass", c.pass);
    if (o.contains(QStringLiteral("enabled")))
        c.enabled = jsonBool(o, "enabled", c.enabled);
    return c;
}

QJsonObject writeSection(const DbConnectionConfig& c) {
    QJsonObject o;
    o[QStringLiteral("driver")]  = c.driver;
    o[QStringLiteral("dbPath")]  = c.dbPath;
    o[QStringLiteral("host")]    = c.host;
    o[QStringLiteral("port")]    = c.port;
    o[QStringLiteral("dbName")]  = c.dbName;
    o[QStringLiteral("user")]    = c.user;
    o[QStringLiteral("pass")]    = c.pass;
    o[QStringLiteral("enabled")] = c.enabled;
    return o;
}
}  // namespace

DbConfigManager* DbConfigManager::instance() {
    static DbConfigManager s;
    return &s;
}

QString DbConfigManager::defaultConfigPath() {
    QDir home(QDir::home());
    if (!home.exists(QStringLiteral("SketchCAD")))
        home.mkpath(QStringLiteral("SketchCAD"));
    return home.filePath(QStringLiteral("SketchCAD/db_config.json"));
}

QString DbConfigManager::defaultDrawingPath() {
    QDir home(QDir::home());
    if (!home.exists(QStringLiteral("SketchCAD")))
        home.mkpath(QStringLiteral("SketchCAD"));
    return home.filePath(QStringLiteral("SketchCAD/sketchcad_drawings.db"));
}

bool DbConfigManager::load() {
    lastError_.clear();
    // 安全默认：drawing=SQLite 文件；collab=未启用。
    DbConnectionConfig drawing;
    drawing.driver = QStringLiteral("QSQLITE");
    drawing.dbPath = defaultDrawingPath();
    drawing.port = 3306;
    DbConnectionConfig collab;
    collab.driver = QStringLiteral("QMYSQL");
    collab.host = QStringLiteral("localhost");
    collab.port = 3306;
    collab.enabled = false;

    QFile f(defaultConfigPath());
    if (!f.exists()) {
        drawing_ = drawing;
        collab_ = collab;
        return false;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        lastError_ = f.errorString();
        drawing_ = drawing;
        collab_ = collab;
        return false;
    }
    const QByteArray data = f.readAll();
    f.close();
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        lastError_ = perr.errorString().isEmpty() ? QStringLiteral("invalid JSON") : perr.errorString();
        drawing_ = drawing;
        collab_ = collab;
        return false;
    }
    const QJsonObject o = doc.object();

    if (o.contains(QStringLiteral("drawing")) && o.value(QStringLiteral("drawing")).isObject()) {
        drawing = readSection(o.value(QStringLiteral("drawing")).toObject(), drawing);
    } else {
        // 旧扁平格式：整份对象即 drawing 段（平滑升级）
        drawing = readSection(o, drawing);
    }
    if (o.contains(QStringLiteral("collab")) && o.value(QStringLiteral("collab")).isObject()) {
        collab = readSection(o.value(QStringLiteral("collab")).toObject(), collab);
    } else if (o.contains(QStringLiteral("driver"))) {
        // 旧扁平格式无独立协同段：沿用同一连接参数，但默认不启用，
        // 由后端/用户显式开启，避免把图档库误当作协同库。
        collab = readSection(o, collab);
        collab.enabled = false;
    }
    if (drawing.dbPath.isEmpty()) drawing.dbPath = defaultDrawingPath();

    drawing_ = drawing;
    collab_ = collab;
    return true;
}

bool DbConfigManager::save() {
    lastError_.clear();
    QJsonObject o;
    o[QStringLiteral("version")] = 2;
    o[QStringLiteral("drawing")] = writeSection(drawing_);
    o[QStringLiteral("collab")]  = writeSection(collab_);
    QSaveFile f(defaultConfigPath());
    if (!f.open(QIODevice::WriteOnly)) {
        lastError_ = f.errorString();
        return false;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        lastError_ = f.errorString();
        return false;
    }
    emit changed();
    return true;
}

void DbConfigManager::setDrawing(const DbConnectionConfig& cfg) {
    drawing_ = cfg;
    if (drawing_.dbPath.isEmpty()) drawing_.dbPath = defaultDrawingPath();
}

void DbConfigManager::setCollab(const DbConnectionConfig& cfg) {
    collab_ = cfg;
}

} // namespace SketchCAD
