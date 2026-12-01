#pragma once

#include <QString>

#include "AuthService.h"

// P9-08：集中权限矩阵。服务端为唯一权威，界面层镜像此矩阵仅作提示。
enum class AccessRole {
    ReadOnly = 0,
    Editor = 1,
    MainClient = 2,
    Admin = 3,
};

class PermissionService {
public:
    static AccessRole globalRole(const UserContext& user) {
        if (!user.valid) return AccessRole::ReadOnly;
        if (user.role == QStringLiteral("admin")) return AccessRole::Admin;
        if (user.role == QStringLiteral("editor")) return AccessRole::Editor;
        return AccessRole::ReadOnly;
    }

    static const char* roleName(AccessRole role) {
        switch (role) {
            case AccessRole::ReadOnly: return "readonly";
            case AccessRole::Editor: return "editor";
            case AccessRole::MainClient: return "main_client";
            case AccessRole::Admin: return "admin";
        }
        return "readonly";
    }

    static bool atLeast(const UserContext& user, AccessRole required) {
        return static_cast<int>(globalRole(user)) >= static_cast<int>(required);
    }

    // action: read / execute / save / submit / confirm / reject / transfer / export / history / audit / join / session
    static bool can(const UserContext& user, const QString& action, bool isMainClient) {
        if (!user.valid) return false;
        if (action == QStringLiteral("read") || action == QStringLiteral("history") ||
            action == QStringLiteral("audit") || action == QStringLiteral("join")) {
            return true;
        }
        if (action == QStringLiteral("execute") || action == QStringLiteral("save") ||
            action == QStringLiteral("submit") || action == QStringLiteral("export") ||
            action == QStringLiteral("session")) {
            return atLeast(user, AccessRole::Editor);
        }
        if (action == QStringLiteral("confirm") || action == QStringLiteral("reject") ||
            action == QStringLiteral("transfer")) {
            // 主客户端身份为会话级：需 clientId+userId 同时匹配；admin 可覆盖。
            return atLeast(user, AccessRole::Admin) || isMainClient;
        }
        return false;
    }
};
