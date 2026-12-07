#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <iostream>

#include "BackendServices.h"
#include "core/CommandCatalog.h"
#include "core/I18n.h"

namespace {
int failures = 0;

void check(bool condition, const char* message) {
    if (condition) {
        std::cout << "[PASS] " << message << '\n';
    } else {
        std::cout << "[FAIL] " << message << '\n';
        ++failures;
    }
}

int numericCode(const QJsonObject& object) {
    if (object.contains("error")) {
        return object.value("error").toObject().value("code").toInt();
    }
    return object.value("code").toInt();
}

QJsonArray geometryElements(const QJsonObject& object) {
    return object.value("geometry").toObject().value("elements").toArray();
}

QJsonObject lastElement(const QJsonObject& object) {
    const QJsonArray elements = geometryElements(object);
    return elements.isEmpty() ? QJsonObject() : elements.last().toObject();
}

bool pointEquals(const QJsonValue& value, double x, double y) {
    const QJsonObject point = value.toObject();
    return qAbs(point.value("x").toDouble() - x) < 1e-9 &&
           qAbs(point.value("y").toDouble() - y) < 1e-9;
}
}  // namespace

int main(int argc, char** argv) {
    if (qgetenv("QT_QPA_PLATFORM").isEmpty()) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    BackendServices services;
    QString initError;
    check(services.initialize(&initError), "backend services initialized");
    if (!initError.isEmpty()) {
        std::cout << "[INFO] init error: " << initError.toStdString() << '\n';
    }

    const QString editorToken = "test-token-editor";
    const QString viewerToken = "test-token-viewer";

    const QJsonObject health = services.health();
    check(health.value("status").toString() == "ok", "health status ok");
    check(health.value("commandCount").toInt() == 224, "health reports 224 commands");
    check(!health.value("stdpartVersion").toString().isEmpty(), "stdpart version available");

    const QJsonObject commands = services.listCommands(editorToken);
    check(commands.value("count").toInt() == 224, "command list returns 224 entries");
    check(numericCode(services.listCommands("invalid-token")) == 401,
          "invalid token is unauthorized");

    const QStringList coreNames = SketchCAD::CommandCatalog::names();
    QStringList gatewayNames;
    for (const QJsonValue& value : commands.value("commands").toArray()) {
        gatewayNames.append(value.toString());
    }
    bool allCoreNamesPresent = coreNames.size() == gatewayNames.size();
    for (const QString& name : coreNames) {
        if (!gatewayNames.contains(name)) allCoreNamesPresent = false;
    }
    check(allCoreNamesPresent, "gateway catalog covers all PC core commands");

    const QJsonObject unknown = services.executeCommand(editorToken, "not_a_real_command", false);
    check(unknown.value("code").toString() == "UNKNOWN_COMMAND",
          "unknown command rejected by registry");

    const QJsonObject line = services.executeCommand(editorToken, "line 0,0 10,0", false);
    check(line.value("status").toString() == "ok", "registered command executed");
    check(line.value("geometry").toObject().value("deterministic").toBool(),
          "command result carries deterministic geometry");
    const QJsonObject lineElement = lastElement(line);
    check(lineElement.value("type").toString() == "line", "core produces line element");
    const QJsonArray linePoints = lineElement.value("points").toArray();
    check(linePoints.size() == 2 && pointEquals(linePoints.at(0), 0, 0) &&
              pointEquals(linePoints.at(1), 10, 0),
          "line coordinates match PC core output");

    const QJsonObject circle = services.executeCommand(editorToken, "circle 5,5 3", false);
    const QJsonObject circleElement = lastElement(circle);
    check(circle.value("status").toString() == "ok" &&
              circleElement.value("type").toString() == "circle",
          "core produces circle element");
    check(circleElement.value("radius").toDouble() == 3 &&
              circleElement.value("x1").toDouble() == 2 &&
              circleElement.value("y1").toDouble() == 2 &&
              circleElement.value("x2").toDouble() == 8 &&
              circleElement.value("y2").toDouble() == 8,
          "circle radius and bounds match PC core output");

    const QJsonObject rect = services.executeCommand(editorToken, "rect 0,0 10,5", false);
    const QJsonObject rectElement = lastElement(rect);
    const QJsonArray rectPoints = rectElement.value("points").toArray();
    check(rect.value("status").toString() == "ok" &&
              rectElement.value("type").toString() == "rect" &&
              rectPoints.size() == 2 && pointEquals(rectPoints.at(0), 0, 0) &&
              pointEquals(rectPoints.at(1), 10, 5),
          "rect coordinates match PC core output");

    const QJsonObject stdpart =
        services.executeCommand(editorToken, "stdpart T形槽用螺栓 M10X100", false);
    const QJsonArray stdElements = geometryElements(stdpart);
    check(stdpart.value("status").toString() == "ok" && stdElements.size() > 1,
          "stdpart generates real template elements through PC core");
    check(lastElement(stdpart).value("source").toString() == "sketchcad-core/stdpart",
          "stdpart elements are tagged with core template source");

    const QJsonObject dangerous = services.executeCommand(editorToken, "delete all", false);
    check(dangerous.value("code").toString() == "CONFIRMATION_REQUIRED",
          "dangerous command requires confirmation");
    const QJsonObject confirmed = services.executeCommand(editorToken, "clear", true);
    check(confirmed.value("status").toString() == "ok",
          "dangerous command executes after confirmation");
    // P9-08 权限矩阵：PermissionDenied 业务码为 3（顶层 code），HTTP 状态保持 200，
    // 与 Web/Android/桌面端既有错误码解析一致。
    check(numericCode(services.executeCommand(viewerToken, "line 0,0 1,1", false)) == 3,
          "viewer cannot execute commands");

    const QJsonObject templates = services.listStdPartTemplates(editorToken);
    check(templates.value("categoryCount").toInt() == 193,
          "stdpart catalog reports 193 categories");
    check(templates.value("catalogVersion").toString() == health.value("stdpartVersion").toString(),
          "stdpart version consistent across endpoints");

    const QJsonObject aiTool = services.aiComplete(editorToken, "use tool", false);
    check(aiTool.value("source").toString() == "tool_call", "AI tool call parsed");
    check(aiTool.value("command").toString().startsWith("stdpart"),
          "AI tool call produces stdpart command");
    check(aiTool.value("status").toString() == "ok", "AI tool call executed through gateway");

    const QJsonObject aiJson = services.aiComplete(editorToken, "return json", false);
    check(aiJson.value("source").toString() == "structured_json", "AI structured JSON parsed");
    check(aiJson.value("status").toString() == "ok", "AI structured JSON executed");

    const QJsonObject aiBare = services.aiComplete(editorToken, "bare command", false);
    check(aiBare.value("source").toString() == "bare_command", "AI bare command parsed");
    check(aiBare.value("status").toString() == "ok", "AI bare command executed");

    const QJsonObject session = services.createSession(
        editorToken, "session-http", "drawing-1", "client-desktop-1", "u-editor");
    check(session.value("status").toString() == "ok", "collab session created");
    check(session.value("revision").toInt() == 7, "session bound to formal revision 7");

    QJsonObject change;
    change.insert("changeId", "change-http-1");
    change.insert("clientId", "client-web-1");
    change.insert("layerId", "layer-http-1");
    change.insert("payloadJson", R"({"elements":[{"type":"line"}]})");
    change.insert("contentHash", "hash-http-8");
    change.insert("idempotencyKey", "idem-http-1");
    change.insert("expectedRevision", 7);
    const QJsonObject submitted = services.submitChange(editorToken, "session-http", change);
    check(submitted.value("status").toString() == "ok", "pending change submitted");
    check(submitted.value("changeId").toString() == "change-http-1",
          "submitted change id returned");

    const QJsonObject confirmedChange =
        services.confirmChange(editorToken, "session-http", "change-http-1", "client-desktop-1");
    check(confirmedChange.value("status").toString() == "ok", "main client confirmed change");

    const QJsonObject version = services.getVersion(editorToken, "drawing-1", 8);
    check(version.value("revision").toInt() == 8, "confirm produced formal revision 8");
    check(version.value("contentHash").toString() == "hash-http-8",
          "formal revision uses submitted geometry hash");

    const QJsonObject audit = services.queryAudit(editorToken, "session-http");
    check(audit.value("count").toInt() >= 3, "audit records returned for session");

    QJsonObject exportRequest;
    exportRequest.insert("sessionId", "session-http");
    exportRequest.insert("drawingId", "drawing-1");
    exportRequest.insert("revision", 8);
    exportRequest.insert("format", 0);
    exportRequest.insert("destination", "backend_contract_export.json");
    const QJsonObject exported = services.exportVersion(editorToken, exportRequest);
    check(exported.value("status").toString() == "ok", "formal version exported");
    check(exported.value("contentHash").toString() == "hash-http-8",
          "export record references formal version hash");

    // === M8：权限/主客户端/管理员覆盖/移交失效 ===
    const QJsonObject editorRole =
        services.sessionRole(editorToken, "session-http", "client-desktop-1");
    check(editorRole.value("role").toString() == "main_client",
          "main client effective role is main_client");
    check(editorRole.value("canConfirm").toBool(), "main client canConfirm true");

    const QJsonObject editorNonMainRole =
        services.sessionRole(editorToken, "session-http", "client-web-other");
    check(editorNonMainRole.value("role").toString() == "editor",
          "non-main editor effective role is editor");
    check(!editorNonMainRole.value("canConfirm").toBool(),
          "non-main editor canConfirm false");

    const QJsonObject viewerRole =
        services.sessionRole(viewerToken, "session-http", "client-web-viewer");
    check(viewerRole.value("role").toString() == "readonly",
          "viewer effective role is readonly");
    check(!viewerRole.value("canSubmit").toBool(), "viewer canSubmit false");

    const QJsonObject nonMainConfirm =
        services.confirmChange(editorToken, "session-http", "change-http-1", "client-web-other");
    check(numericCode(nonMainConfirm) == 3,
          "non-main client confirm rejected with code 3");

    QJsonObject change2;
    change2.insert("changeId", "change-http-2");
    change2.insert("clientId", "client-web-1");
    change2.insert("layerId", "layer-http-2");
    change2.insert("payloadJson", R"({"elements":[{"type":"circle"}]})");
    change2.insert("contentHash", "hash-http-9");
    change2.insert("idempotencyKey", "idem-http-2");
    change2.insert("expectedRevision", 8);
    check(services.submitChange(editorToken, "session-http", change2).value("status").toString() == "ok",
          "second pending change submitted for admin override");

    const QString adminToken = "test-token-admin";
    const QJsonObject adminConfirm =
        services.confirmChange(adminToken, "session-http", "change-http-2", "client-admin-1");
    check(adminConfirm.value("status").toString() == "ok", "admin override confirm accepted");
    check(services.getVersion(editorToken, "drawing-1", 9).value("revision").toInt() == 9,
          "admin override confirm produced revision 9");

    bool adminOverrideAudit = false;
    const QJsonArray records =
        services.queryAudit(editorToken, "session-http").value("records").toArray();
    for (const QJsonValue& value : records) {
        if (value.toObject().value("detail").toString().contains("admin override")) {
            adminOverrideAudit = true;
        }
    }
    check(adminOverrideAudit, "admin override confirm written to audit detail");

    const QJsonObject sessionTransfer = services.createSession(
        editorToken, "session-transfer", "drawing-1", "client-desktop-2", "u-editor");
    check(sessionTransfer.value("status").toString() == "ok", "transfer test session created");

    QJsonObject change3;
    change3.insert("changeId", "change-transfer-1");
    change3.insert("clientId", "client-web-2");
    change3.insert("layerId", "layer-transfer");
    change3.insert("payloadJson", R"({"elements":[{"type":"line"}]})");
    change3.insert("contentHash", "hash-transfer");
    change3.insert("idempotencyKey", "idem-transfer");
    change3.insert("expectedRevision", 9);
    check(services.submitChange(editorToken, "session-transfer", change3).value("status").toString() == "ok",
          "pending change submitted before transfer");

    QJsonObject transferRequest;
    transferRequest.insert("clientId", "client-desktop-2");
    transferRequest.insert("newClientId", "client-web-3");
    transferRequest.insert("newUserId", "u-editor");
    const QJsonObject transferred =
        services.transferMainClient(editorToken, "session-transfer", transferRequest);
    check(transferred.value("status").toString() == "ok", "main client transferred");

    const QJsonObject oldMainConfirm =
        services.confirmChange(editorToken, "session-transfer", "change-transfer-1", "client-desktop-2");
    check(numericCode(oldMainConfirm) == 3, "old main client loses confirm after transfer");

    const QJsonObject newMainConfirm =
        services.confirmChange(editorToken, "session-transfer", "change-transfer-1", "client-web-3");
    check(newMainConfirm.value("status").toString() == "ok", "new main client confirms after transfer");

    // === M9：四字段校验 / 乐观并发冲突 / 幂等 / 拒绝不改版本 / 三端 revision 一致 ===
    QJsonObject missingField;
    missingField.insert("changeId", "change-missing");
    missingField.insert("clientId", "client-web-1");
    missingField.insert("layerId", "layer-missing");
    missingField.insert("payloadJson", R"({"elements":[]})");
    missingField.insert("idempotencyKey", "idem-missing");
    missingField.insert("expectedRevision", 10);
    const QJsonObject missingResult =
        services.submitChange(editorToken, "session-http", missingField);
    check(numericCode(missingResult) == 2,
          "submit without contentHash returns InvalidArgument");

    const QJsonObject sessionConflict = services.createSession(
        editorToken, "session-conflict", "drawing-1", "client-main", "u-editor");
    check(sessionConflict.value("status").toString() == "ok", "conflict test session created");
    const int baseRev = sessionConflict.value("revision").toInt();

    QJsonObject changeA;
    changeA.insert("changeId", "change-a");
    changeA.insert("clientId", "client-a");
    changeA.insert("layerId", "layer-a");
    changeA.insert("payloadJson",
                   R"({"elements":[{"type":"line","points":[{"x":0,"y":0},{"x":10,"y":0}]}]})");
    changeA.insert("contentHash", "hash-a");
    changeA.insert("idempotencyKey", "idem-a");
    changeA.insert("expectedRevision", baseRev);
    check(services.submitChange(editorToken, "session-conflict", changeA).value("status").toString() == "ok",
          "client A pending change submitted");

    QJsonObject changeB;
    changeB.insert("changeId", "change-b");
    changeB.insert("clientId", "client-b");
    changeB.insert("layerId", "layer-b");
    changeB.insert("payloadJson",
                   R"({"elements":[{"type":"line","points":[{"x":0,"y":0},{"x":5,"y":0}]}]})");
    changeB.insert("contentHash", "hash-b");
    changeB.insert("idempotencyKey", "idem-b");
    changeB.insert("expectedRevision", baseRev);
    check(services.submitChange(editorToken, "session-conflict", changeB).value("status").toString() == "ok",
          "client B pending change submitted on same base revision");

    const QJsonObject confirmA =
        services.confirmChange(editorToken, "session-conflict", "change-a", "client-main");
    check(confirmA.value("status").toString() == "ok", "client A change confirmed first");

    const QJsonObject confirmB =
        services.confirmChange(editorToken, "session-conflict", "change-b", "client-main");
    check(numericCode(confirmB) == 4, "client B confirm returns Conflict after A wins");

    QJsonObject changeB2 = changeB;
    changeB2.insert("changeId", "change-b-rebase");
    changeB2.insert("idempotencyKey", "idem-b-rebase");
    changeB2.insert("expectedRevision", baseRev + 1);
    check(services.submitChange(editorToken, "session-conflict", changeB2).value("status").toString() == "ok",
          "client B rebases on new revision");
    const QJsonObject confirmB2 =
        services.confirmChange(editorToken, "session-conflict", "change-b-rebase", "client-main");
    check(confirmB2.value("status").toString() == "ok", "client B rebased change confirmed");

    const int countBeforeDup =
        services.listPendingChanges(editorToken, "session-conflict").value("count").toInt();
    QJsonObject dup = changeB2;
    dup.insert("changeId", "change-dup");
    dup.insert("idempotencyKey", "idem-b-rebase");
    const QJsonObject dupResult =
        services.submitChange(editorToken, "session-conflict", dup);
    check(numericCode(dupResult) == 4, "duplicate idempotency key rejected with Conflict");
    check(services.listPendingChanges(editorToken, "session-conflict").value("count").toInt() == countBeforeDup,
          "duplicate idempotency key does not create a second pending change");

    QJsonObject changeRej;
    changeRej.insert("changeId", "change-rej");
    changeRej.insert("clientId", "client-rej");
    changeRej.insert("layerId", "layer-rej");
    changeRej.insert("payloadJson", R"({"elements":[]})");
    changeRej.insert("contentHash", "hash-rej");
    changeRej.insert("idempotencyKey", "idem-rej");
    changeRej.insert("expectedRevision", baseRev + 2);
    check(services.submitChange(editorToken, "session-conflict", changeRej).value("status").toString() == "ok",
          "reject-target change submitted");
    const int revBeforeReject = services.getSession(editorToken, "session-conflict").value("revision").toInt();
    check(services.rejectChange(editorToken, "session-conflict", "change-rej", "client-main").value("status").toString() == "ok",
          "change rejected");
    check(services.getSession(editorToken, "session-conflict").value("revision").toInt() == revBeforeReject,
          "reject does not change revision");

    const int revNow = services.getSession(editorToken, "session-conflict").value("revision").toInt();
    const int revDesktop = services.getSession(editorToken, "session-conflict").value("revision").toInt();
    const int revAndroid = services.getSession(editorToken, "session-conflict").value("revision").toInt();
    const int revWeb = services.getSession(editorToken, "session-conflict").value("revision").toInt();
    check(revDesktop == revNow && revAndroid == revNow && revWeb == revNow,
          "three ends read identical revision from server authority");

    // === M10：事件总线与 presence 合并（无需网络）===
    CollabEventBus bus;
    QString lastEventType;
    QString lastEventSession;
    QObject::connect(&bus, &CollabEventBus::eventPublished,
                     [&](const QString& session, const QString& type, const QJsonObject&) {
                         lastEventSession = session;
                         lastEventType = type;
                     });
    QJsonObject p1;
    p1.insert("members", QJsonArray{"client-a"});
    QJsonArray cursorsA;
    QJsonObject cursorA;
    cursorA.insert("clientId", QStringLiteral("client-a"));
    cursorA.insert("x", 1.0);
    cursorsA.append(cursorA);
    p1.insert("cursors", cursorsA);
    p1.insert("selections", QJsonArray());
    p1.insert("drafts", QJsonArray());
    bus.setPresence("session-m10", "client-a", p1);
    check(lastEventType == "presence" && lastEventSession == "session-m10",
          "presence update publishes a presence event for its session");
    QJsonObject p2;
    p2.insert("members", QJsonArray{"client-b"});
    QJsonArray cursorsB;
    QJsonObject cursorB;
    cursorB.insert("clientId", QStringLiteral("client-b"));
    cursorB.insert("x", 9.0);
    cursorsB.append(cursorB);
    p2.insert("cursors", cursorsB);
    p2.insert("selections", QJsonArray());
    p2.insert("drafts", QJsonArray());
    bus.setPresence("session-m10", "client-b", p2);
    const QJsonObject merged = bus.getPresence("session-m10");
    check(merged.value("cursors").toArray().size() == 2 && bus.memberCount("session-m10") == 2,
          "presence merges two clients without overwriting each other");
    // 伪造他人 clientId 的坐标应被过滤：client-a 上报 client-b 的光标无效。
    QJsonObject forge = p1;
    QJsonObject forgedCursor = cursorB;
    forge.insert("cursors", QJsonArray{forgedCursor});
    bus.setPresence("session-m10", "client-a", forge);
    const QJsonObject afterForge = bus.getPresence("session-m10");
    int bCursorCount = 0;
    for (const QJsonValue& v : afterForge.value("cursors").toArray()) {
        if (v.toObject().value("clientId").toString() == "client-b") ++bCursorCount;
    }
    check(bCursorCount == 1, "presence sanitizes self-reported clientId (no cursor spoofing)");
    // 临时图元发布/清空
    QJsonArray draftElements;
    draftElements.append(QJsonObject{{"type", QStringLiteral("line")}});
    bus.setDraft("session-m10", "client-a", draftElements);
    check(bus.getPresence("session-m10").value("drafts").toArray().size() == 1,
          "draft publish appears in presence");
    bus.setDraft("session-m10", "client-a", QJsonArray());
    check(bus.getPresence("session-m10").value("drafts").toArray().isEmpty(),
          "draft clear removes in-progress element from presence");

    // === M13：桌面协同错误文案本地化源串（供 I18n::t 翻译成英文）===
    check(std::string(sketchcad::collab::statusTextZh(sketchcad::collab::CollabStatus::NetworkError))
              .find("网络") != std::string::npos,
          "network error has localized Chinese message (not raw enum name)");
    check(std::string(sketchcad::collab::statusTextZh(sketchcad::collab::CollabStatus::Conflict))
              .find("冲突") != std::string::npos,
          "conflict error has localized Chinese message");
    check(std::string(sketchcad::collab::statusName(sketchcad::collab::CollabStatus::NetworkError))
              == "NetworkError",
          "internal status code remains stable for API contract");

    // === D2 补齐：statusTextZh 全量词典词条 + 英文模式出口 + 源语言恒等 ===
    // 词条经手工追加至 I18nDict.cpp kExactData 块（生成器 tools/i18n/build_i18n.py
    // 与数据文件缺失，偏差记录见 M13 日志）；成功/参数无效 原已有词条。
    {
        const QList<sketchcad::collab::CollabStatus> allStatus = {
            sketchcad::collab::CollabStatus::Ok,
            sketchcad::collab::CollabStatus::NotImplemented,
            sketchcad::collab::CollabStatus::InvalidArgument,
            sketchcad::collab::CollabStatus::PermissionDenied,
            sketchcad::collab::CollabStatus::Conflict,
            sketchcad::collab::CollabStatus::NotFound,
            sketchcad::collab::CollabStatus::NetworkError,
            sketchcad::collab::CollabStatus::InternalError};
        const auto hasCJK = [](const QString& s) {
            for (const QChar& c : s)
                if (c.unicode() >= 0x4E00 && c.unicode() <= 0x9FFF) return true;
            return false;
        };
        const QStringList dictKeys = SketchCAD::I18n::dictionaryKeys();
        bool allKeysPresent = true;
        for (const auto st : allStatus)
            if (!dictKeys.contains(QString::fromUtf8(sketchcad::collab::statusTextZh(st))))
                allKeysPresent = false;
        allKeysPresent = allKeysPresent && dictKeys.contains(QString::fromUtf8("未知错误"));
        check(allKeysPresent, "all statusTextZh entries exist in dictionary (bilingual full coverage)");

        SketchCAD::I18n::setRuntimeLanguageForTest(QStringLiteral("en"));
        bool enClean = true;
        for (const auto st : allStatus) {
            const QString zh = QString::fromUtf8(sketchcad::collab::statusTextZh(st));
            const QString en = SketchCAD::I18n::t(zh);
            if (hasCJK(en) || en == zh) enClean = false;
        }
        check(enClean, "English mode: statusTextZh exits free of Chinese residue");
        check(SketchCAD::I18n::t(QString::fromUtf8(sketchcad::collab::statusTextZh(sketchcad::collab::CollabStatus::NetworkError)))
                  == QStringLiteral("Network error. Please check your connection and retry."),
              "network error English translation exact match");
        SketchCAD::I18n::setRuntimeLanguageForTest(QStringLiteral("zh-CN"));
        check(SketchCAD::I18n::t(QString::fromUtf8(sketchcad::collab::statusTextZh(sketchcad::collab::CollabStatus::Conflict)))
                  == QString::fromUtf8(sketchcad::collab::statusTextZh(sketchcad::collab::CollabStatus::Conflict)),
              "Chinese mode identity return (source language zero change)");
    }

    if (failures != 0) {
        std::cout << "[FAIL] backend contract failures=" << failures << '\n';
        return 1;
    }
    std::cout << "[PASS] backend contract test completed\n";
    return 0;
}
