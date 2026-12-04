#pragma once

#include <QAbstractSocket>
#include <QHash>
#include <QJsonObject>
#include <QTcpServer>

#include "BackendServices.h"

class QTcpSocket;

class HttpServer : public QTcpServer {
    Q_OBJECT

public:
    explicit HttpServer(BackendServices& services, QObject* parent = nullptr);

    bool start(const QString& host, quint16 port, QString* error = nullptr);

private slots:
    void onReadyRead();
    void onDisconnected();
    void broadcastEvent(const QString& sessionId, const QString& eventType,
                        const QJsonObject& payload);

private:
    void incomingConnection(qintptr handle) override;
    void handleRequest(QTcpSocket* socket,
                       const QString& method,
                       const QString& path,
                       const QJsonObject& body,
                       const QString& authorization);
    void sendResponse(QTcpSocket* socket, int statusCode, const QJsonObject& payload);
    // SSE：保持长连接，写 text/event-stream 头与首帧；sessionId 为空表示订阅全部事件。
    void startSse(QTcpSocket* socket, const QString& sessionId, const QString& token);

    BackendServices& services_;
    QHash<QTcpSocket*, QByteArray> buffers_;
    // M10：SSE 订阅者 socket → 订阅的 sessionId（空 = 全部）
    QHash<QTcpSocket*, QString> sseClients_;
};
