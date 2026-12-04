#pragma once

// CollabEventBus — 协同事件广播与 presence 内存态。
//
// 设计边界（M10）：
//  * 后端是唯一事件源：写操作成功后才 publish，失败不广播；
//  * SSE 连接由 HttpServer 订阅本信号，按 sessionId 过滤下发；
//  * presence 为易失状态（TTL 30s），不进正式版本、不触发 revision；
//  * 仅承载可见性，不承担权限裁决（权限仍由 PermissionService/CollabServerService 负责）。

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>

class CollabEventBus : public QObject {
    Q_OBJECT

public:
    // 事件类型常量（与 web/src/api.ts 的 SSE_EVENTS 对齐）
    static constexpr const char* Ready = "ready";
    static constexpr const char* Pending = "pending";
    static constexpr const char* Confirm = "confirm";
    static constexpr const char* Reject = "reject";
    static constexpr const char* Transfer = "transfer";
    static constexpr const char* Version = "version";
    static constexpr const char* Export = "export";
    static constexpr const char* Presence = "presence";

    explicit CollabEventBus(QObject* parent = nullptr);

    // sessionId 为空表示广播给所有 SSE 客户端（如无会话归属的正式版本变更）。
    void publish(const QString& sessionId, const QString& eventType,
                 const QJsonObject& payload);

    // ---- presence（按 session → client 存储，GET 时合并并剔除 TTL 过期项）----
    void setPresence(const QString& sessionId, const QString& clientId,
                     const QJsonObject& selfPresence);
    void setDraft(const QString& sessionId, const QString& clientId,
                  const QJsonArray& elements);
    QJsonObject getPresence(const QString& sessionId);
    int memberCount(const QString& sessionId);

    void setPresenceTtlMs(qint64 ms) { ttlMs_ = ms; }

signals:
    void eventPublished(const QString& sessionId, const QString& eventType,
                        const QJsonObject& payload);

private:
    struct Entry {
        QJsonObject presence;
        qint64 updatedAtMs = 0;
    };
    void prune(const QString& sessionId);

    QHash<QString, QHash<QString, Entry>> sessions_;
    qint64 ttlMs_ = 30000;
};
