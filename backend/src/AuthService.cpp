#include "AuthService.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

bool AuthService::load(const QString& usersPath, QString* error) {
    QFile file(usersPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QString("cannot open users config: %1").arg(usersPath);
        }
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        if (error) {
            *error = QString("invalid users config: %1").arg(parseError.errorString());
        }
        return false;
    }
    users_ = document.array();
    return true;
}

UserContext AuthService::authenticateToken(const QString& token) const {
    UserContext context;
    if (token.isEmpty()) {
        return context;
    }
    for (const QJsonValue& value : users_) {
        const QJsonObject user = value.toObject();
        if (user.value("token").toString() == token) {
            context.valid = true;
            context.userId = user.value("userId").toString();
            context.username = user.value("username").toString();
            context.role = user.value("role").toString();
            context.token = token;
            return context;
        }
    }
    return context;
}

UserContext AuthService::login(const QString& username, const QString& password) const {
    for (const QJsonValue& value : users_) {
        const QJsonObject user = value.toObject();
        if (user.value("username").toString() == username &&
            user.value("password").toString() == password) {
            UserContext context;
            context.valid = true;
            context.userId = user.value("userId").toString();
            context.username = username;
            context.role = user.value("role").toString();
            context.token = user.value("token").toString();
            return context;
        }
    }
    return UserContext();
}

bool AuthService::hasRole(const UserContext& user, const QString& requiredRole) {
    if (!user.valid) {
        return false;
    }
    return user.role == "admin" || user.role == requiredRole;
}
