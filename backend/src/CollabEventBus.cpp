#include "CollabEventBus.h"

#include <QDateTime>
#include <QJsonArray>

CollabEventBus::CollabEventBus(QObject* parent) : QObject(parent) {}

void CollabEventBus::publish(const QString& sessionId, const QString& eventType,
                             const QJsonObject& payload) {
    emit eventPublished(sessionId, eventType, payload);
}

void CollabEventBus::prune(const QString& sessionId) {
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto client = it->begin(); client != it->end();) {
        if (now - client->updatedAtMs > ttlMs_) {
            client = it->erase(client);
        } else {
            ++client;
        }
    }
    if (it->isEmpty()) sessions_.erase(it);
}

void CollabEventBus::setPresence(const QString& sessionId, const QString& clientId,
                                 const QJsonObject& selfPresence) {
    if (sessionId.isEmpty() || clientId.isEmpty()) return;
    Entry& entry = sessions_[sessionId][clientId];
    // 只保留该 client 自己的可见性数据，避免伪造他人光标/选中。
    QJsonObject sanitized;
    sanitized.insert(QStringLiteral("members"), QJsonArray{clientId});
    QJsonArray cursors;
    for (const QJsonValue& v : selfPresence.value(QStringLiteral("cursors")).toArray()) {
        QJsonObject cursor = v.toObject();
        if (cursor.value(QStringLiteral("clientId")).toString() == clientId) cursors.append(cursor);
    }
    QJsonArray selections;
    for (const QJsonValue& v : selfPresence.value(QStringLiteral("selections")).toArray()) {
        QJsonObject sel = v.toObject();
        if (sel.value(QStringLiteral("clientId")).toString() == clientId) selections.append(sel);
    }
    QJsonArray drafts;
    for (const QJsonValue& v : selfPresence.value(QStringLiteral("drafts")).toArray()) {
        QJsonObject draft = v.toObject();
        if (draft.value(QStringLiteral("clientId")).toString() == clientId) drafts.append(draft);
    }
    sanitized.insert(QStringLiteral("cursors"), cursors);
    sanitized.insert(QStringLiteral("selections"), selections);
    sanitized.insert(QStringLiteral("drafts"), drafts);
    entry.presence = sanitized;
    entry.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    prune(sessionId);
    // presence 变化本身也是事件：其它端可及时刷新（与正式版本 revision 无关）。
    publish(sessionId, Presence, getPresence(sessionId));
}

void CollabEventBus::setDraft(const QString& sessionId, const QString& clientId,
                              const QJsonArray& elements) {
    if (sessionId.isEmpty() || clientId.isEmpty()) return;
    Entry& entry = sessions_[sessionId][clientId];
    QJsonObject presence = entry.presence;
    QJsonArray drafts;
    if (!elements.isEmpty()) {
        QJsonObject draft;
        draft.insert(QStringLiteral("clientId"), clientId);
        draft.insert(QStringLiteral("elements"), elements);
        drafts.append(draft);
    }
    presence.insert(QStringLiteral("members"), QJsonArray{clientId});
    presence.insert(QStringLiteral("drafts"), drafts);
    if (!presence.contains(QStringLiteral("cursors")))
        presence.insert(QStringLiteral("cursors"), QJsonArray());
    if (!presence.contains(QStringLiteral("selections")))
        presence.insert(QStringLiteral("selections"), QJsonArray());
    entry.presence = presence;
    entry.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    prune(sessionId);
    publish(sessionId, Presence, getPresence(sessionId));
}

QJsonObject CollabEventBus::getPresence(const QString& sessionId) {
    prune(sessionId);
    QJsonArray members;
    QJsonArray cursors;
    QJsonArray selections;
    QJsonArray drafts;
    if (const auto it = sessions_.constFind(sessionId); it != sessions_.constEnd()) {
        for (const Entry& entry : it.value()) {
            for (const QJsonValue& member : entry.presence.value(QStringLiteral("members")).toArray())
                members.append(member);
            for (const QJsonValue& v : entry.presence.value(QStringLiteral("cursors")).toArray())
                cursors.append(v);
            for (const QJsonValue& v : entry.presence.value(QStringLiteral("selections")).toArray())
                selections.append(v);
            for (const QJsonValue& v : entry.presence.value(QStringLiteral("drafts")).toArray())
                drafts.append(v);
        }
    }
    QJsonObject result;
    result.insert(QStringLiteral("members"), members);
    result.insert(QStringLiteral("cursors"), cursors);
    result.insert(QStringLiteral("selections"), selections);
    result.insert(QStringLiteral("drafts"), drafts);
    return result;
}

int CollabEventBus::memberCount(const QString& sessionId) {
    prune(sessionId);
    const auto it = sessions_.constFind(sessionId);
    return it == sessions_.constEnd() ? 0 : it->size();
}
