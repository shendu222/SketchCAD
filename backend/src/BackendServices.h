#pragma once

#include <QJsonObject>
#include <QString>

#include "../src/AiOrchestrationService.h"
#include "../src/AuthService.h"
#include "../src/CommandGateway.h"
#include "../src/CoreEngineAdapter.h"
#include "../src/StdPartTemplateService.h"
#include "CollabServerService.h"
#include "InMemoryCollabRepository.h"
#include "PermissionService.h"

class BackendServices {
public:
    BackendServices();

    bool initialize(QString* error = nullptr);

    AuthService& auth() { return auth_; }
    CommandGateway& commands() { return commands_; }
    StdPartTemplateService& stdpart() { return stdpart_; }
    AiOrchestrationService& ai() { return ai_; }
    sketchcad::server::CollabServerService& collab() { return collab_; }
    sketchcad::server::InMemoryCollabRepository& repository() { return repository_; }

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

private:
    static QJsonObject errorObject(int code, const QString& message);
    QJsonObject forbidden(const QString& action) const;
    bool isMainClientFor(const QString& token, const QString& sessionId,
                         const QString& clientId);

    AuthService auth_;
    CoreEngineAdapter coreAdapter_;
    CommandGateway commands_;
    StdPartTemplateService stdpart_;
    MockAiProvider aiProvider_;
    AiOrchestrationService ai_;
    sketchcad::server::InMemoryCollabRepository repository_;
    sketchcad::server::CollabServerService collab_;
};




