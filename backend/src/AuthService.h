#pragma once

#include <QJsonArray>
#include <QString>

struct UserContext {
    bool valid = false;
    QString userId;
    QString username;
    QString role;
    QString token;
};

class AuthService {
public:
    bool load(const QString& usersPath, QString* error = nullptr);

    UserContext authenticateToken(const QString& token) const;
    UserContext login(const QString& username, const QString& password) const;
    static bool hasRole(const UserContext& user, const QString& requiredRole);

private:
    QJsonArray users_;
};
