#include <QDebug>
#include <QGuiApplication>
#include <QString>
#include <cstdlib>

#include "BackendServices.h"
#include "HttpServer.h"

#include "../src/core/DrawingDb.h"

int main(int argc, char** argv) {
    // 核心引擎可能使用 QtGui 类型（QColor/QFont/QPageLayout），需要平台插件。
    // 仅非 Windows 的无显示服务强制 offscreen（Linux/macOS 服务器）；Windows 默认
    // 使用 windeployqt 已部署的 windows 插件，避免因未打包 qoffscreen.dll 而启动失败。
    // Docker/无显示环境仍可通过 ENV QT_QPA_PLATFORM=offscreen 显式指定。
#ifndef Q_OS_WIN
    if (qgetenv("QT_QPA_PLATFORM").isEmpty()) qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
    QGuiApplication app(argc, argv);

    BackendServices services;
    QString initError;
    if (!services.initialize(&initError)) {
        qCritical() << "[FAIL] backend initialize failed:" << initError;
        return 1;
    }

    // ── 数据库初始化：读取 ~/SketchCAD/db_config.json（PC 工具-选项 可配置），
    // 连接 MySQL（默认 root/123456/localhost:3306/sketchCAD），建 users /
    // collab_sessions 表并种子测试账号。任一失败静默降级：
    // 登录回落 JSON 测试用户，会话回落内存存储，不中断服务。
    services.initDatabase();
    // ──────────────────────────────────────────────────────────────────────

    const QString host = std::getenv("SKETCHCAD_BACKEND_HOST")
                             ? QString::fromLocal8Bit(std::getenv("SKETCHCAD_BACKEND_HOST"))
                             : QStringLiteral("127.0.0.1");
    const QString portText = std::getenv("SKETCHCAD_BACKEND_PORT")
                                 ? QString::fromLocal8Bit(std::getenv("SKETCHCAD_BACKEND_PORT"))
                                 : QStringLiteral("18080");
    bool ok = false;
    const quint16 port = static_cast<quint16>(portText.toUShort(&ok));
    if (!ok) {
        qCritical() << "[FAIL] invalid SKETCHCAD_BACKEND_PORT:" << portText;
        return 1;
    }

    HttpServer server(services);
    QString listenError;
    if (!server.start(host, port, &listenError)) {
        qCritical() << "[FAIL] backend listen failed:" << listenError;
        return 1;
    }

    qInfo() << "[PASS] SketchCAD backend listening on" << host << port;
    qInfo() << "[INFO] apiVersion=v1 commandCount=" << services.commands().commandNames().size()
            << "stdpartVersion=" << services.stdpart().version();
    return app.exec();
}
