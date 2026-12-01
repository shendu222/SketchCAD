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

private:
    void incomingConnection(qintptr handle) override;
    void handleRequest(QTcpSocket* socket,
                       const QString& method,
                       const QString& path,
                       const QJsonObject& body,
                       const QString& authorization);
    void sendResponse(QTcpSocket* socket, int statusCode, const QJsonObject& payload);

    BackendServices& services_;
    QHash<QTcpSocket*, QByteArray> buffers_;
};
