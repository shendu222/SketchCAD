#pragma once

#include <QJsonObject>
#include <QString>

#include <memory>

#include "../src/AiOrchestrationService.h"
#include "../src/AuthService.h"
#include "../src/CommandGateway.h"
#include "../src/CoreEngineAdapter.h"
#include "../src/StdPartTemplateService.h"
#include "CollabEventBus.h"
#include "CollabServerService.h"
#include "ICollabRepository.h"
#include "InMemoryCollabRepository.h"
#include "MySQLCollabRepository.h"
#include "PermissionService.h"

class BackendServices {
public:
    BackendServices();

    bool initialize(QString* error = nullptr);

    AuthService& auth() { return auth_; }
    CommandGateway& commands() { return commands_; }
    StdPartTemplateService& stdpart() { return stdpart_; }
    AiOrchestrationService& ai() { return ai_; }
    sketchcad::server::CollabServerService& collab() { return *collab_; }
    sketchcad::server::ICollabRepository& repository() { return *activeRepository_; }
    // M11：当前仓库类型（"memory" / "mysql"），供 health 与健康检查展示。
    QString repositoryKind() const { return repositoryKind_; }
    CollabEventBus& events() { return events_; }

    QJsonObject health() const;
    QJsonObject requireUser(const QString& token) const;
    QJsonObject login(const QString& username, const QString& password) const;
    QJsonObject listCommands(const QString& token) const;
    QJsonObject executeCommand(const QString& token,
                               const QString& commandLine,
                               bool confirmed);
    QJsonObject listStdPartTemplates(const QString& token) const;
    QJsonObject parsePoint(const QString& token, const QString& text, double baseX, double baseY);
    QJsonObject aiComplete(const QString& token,
                           const QString& prompt,
                           bool confirmed,
                           bool resolveOnly = false);
    QJsonObject saveDocument(const QString& token,
                             const QString& drawingId,
                             int revision,
                             const QString& geometryJson,
                             const QString& contentHash);
    QJsonObject getVersion(const QString& token,
                           const QString& drawingId,
                           int revision);
    // P9-08：历史版本列表、版本差异、权限矩阵与会话有效角色。
    QJsonObject listVersions(const QString& token, const QString& drawingId);
    QJsonObject versionDiff(const QString& token, const QString& drawingId,
                            int fromRevision, int toRevision);
    QJsonObject permissionMatrix(const QString& token);
    QJsonObject sessionRole(const QString& token, const QString& sessionId,
                            const QString& clientId);
    QJsonObject createSession(const QString& token,
                              const QString& sessionId,
                              const QString& drawingId,
                              const QString& mainClientId,
                              const QString& mainUserId);
    QJsonObject submitChange(const QString& token,
                             const QString& sessionId,
                             const QJsonObject& change);
    QJsonObject confirmChange(const QString& token,
                              const QString& sessionId,
                              const QString& changeId,
                              const QString& clientId);
    QJsonObject rejectChange(const QString& token,
                             const QString& sessionId,
                             const QString& changeId,
                             const QString& clientId);
    QJsonObject getSession(const QString& token, const QString& sessionId);
    QJsonObject listPendingChanges(const QString& token, const QString& sessionId);
    QJsonObject queryAudit(const QString& token, const QString& sessionId);
    // P9-08：按 action/actorUserId/targetId 过滤图层审计；审计只追加不修改。
    QJsonObject queryAudit(const QString& token, const QString& sessionId,
                           const QJsonObject& filters);
    QJsonObject transferMainClient(const QString& token,
                                   const QString& sessionId,
                                   const QJsonObject& request);
    QJsonObject exportVersion(const QString& token, const QJsonObject& request);
    // M10：presence 可见性数据（易失，不入正式版本、不触发审计）
    QJsonObject getPresence(const QString& token, const QString& sessionId);
    QJsonObject publishPresence(const QString& token, const QString& sessionId,
                                const QJsonObject& presence);
    QJsonObject publishDraft(const QString& token, const QString& sessionId,
                             const QString& clientId, const QJsonArray& elements);

private:
    static QJsonObject errorObject(int code, const QString& message);
    QJsonObject forbidden(const QString& action) const;
    bool isMainClientFor(const QString& token, const QString& sessionId,
                         const QString& clientId);
    UserContext loginFromMySQL(const QString& username, const QString& password) const;
    // 统一鉴权：JSON 测试用户命中 → 直接返回；未命中且 MySQL 通道可用 →
    // 按 token（= username）回源 MySQL users 表。
    UserContext authenticate(const QString& token) const;
    // 会话读取：内存未命中时从 MySQL collab_sessions 回源并回填内存（重启恢复）。
    bool ensureSession(const QString& sessionId, sketchcad::collab::CollabSessionInfo& outSession);

public:
    // 数据库初始化：DrawingDb 配置加载/连接 + MySQL 认证通道（建表与种子用户）。
    // 连接失败静默降级，不中断服务。
    void initDatabase();

    AuthService auth_;
    CoreEngineAdapter coreAdapter_;
    CommandGateway commands_;
    StdPartTemplateService stdpart_;
    MockAiProvider aiProvider_;
    AiOrchestrationService ai_;
    std::unique_ptr<sketchcad::server::InMemoryCollabRepository> memoryRepository_;
    std::unique_ptr<sketchcad::server::MySQLCollabRepository> mysqlRepository_;
    sketchcad::server::ICollabRepository* activeRepository_ = nullptr;
    QString repositoryKind_ = QStringLiteral("memory");
    std::unique_ptr<sketchcad::server::CollabServerService> collabOwned_;
    sketchcad::server::CollabServerService* collab_ = nullptr;
    CollabEventBus events_;
};




