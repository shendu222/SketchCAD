#include "CollabPanel.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QString>
#include <QUuid>
#include <QVBoxLayout>
#include <utility>

#include "core/I18n.h"

namespace SketchCAD {

namespace {

QString actionName(sketchcad::collab::AuditAction action) {
    using sketchcad::collab::AuditAction;
    switch (action) {
        case AuditAction::Join: return QStringLiteral("加入");
        case AuditAction::SubmitPending: return QStringLiteral("提交待确认");
        case AuditAction::Confirm: return QStringLiteral("确认");
        case AuditAction::Reject: return QStringLiteral("拒绝");
        case AuditAction::TransferMainClient: return QStringLiteral("移交主客户端");
        case AuditAction::Export: return QStringLiteral("导出");
        case AuditAction::VersionCreated: return QStringLiteral("生成正式版本");
    }
    return QStringLiteral("未知");
}

QString selectedChangeId(QListWidget* list) {
    QListWidgetItem* item = list ? list->currentItem() : nullptr;
    return item ? item->data(Qt::UserRole).toString() : QString();
}

}  // namespace

CollabPanel::CollabPanel(const sketchcad::collab::CollabRuntimeConfig& config,
                         SnapshotProvider snapshot, GeometryApplier applier,
                         QWidget* parent)
    : QWidget(parent),
      config_(config),
      adapter_(std::make_unique<sketchcad::collab::HttpCollabAdapter>(config)),
      snapshot_(std::move(snapshot)),
      applier_(std::move(applier)) {
    auto* root = new QVBoxLayout(this);
    statusLabel_ = new QLabel(QStringLiteral("未连接协同服务"), this);
    statusLabel_->setWordWrap(true);
    root->addWidget(statusLabel_);

    auto* buttons = new QHBoxLayout();
    auto* connectButton = new QPushButton(QStringLiteral("加入共享图纸"), this);
    auto* refreshButton = new QPushButton(QStringLiteral("刷新"), this);
    auto* applyButton = new QPushButton(QStringLiteral("载入正式版本"), this);
    auto* submitButton = new QPushButton(QStringLiteral("提交当前图纸"), this);
    buttons->addWidget(connectButton);
    buttons->addWidget(refreshButton);
    buttons->addWidget(applyButton);
    buttons->addWidget(submitButton);
    root->addLayout(buttons);

    auto* reviewButtons = new QHBoxLayout();
    auto* confirmButton = new QPushButton(QStringLiteral("确认选中变更"), this);
    auto* rejectButton = new QPushButton(QStringLiteral("拒绝选中变更"), this);
    auto* transferButton = new QPushButton(QStringLiteral("移交主客户端"), this);
    auto* exportButton = new QPushButton(QStringLiteral("导出正式版本"), this);
    reviewButtons->addWidget(confirmButton);
    reviewButtons->addWidget(rejectButton);
    reviewButtons->addWidget(transferButton);
    reviewButtons->addWidget(exportButton);
    root->addLayout(reviewButtons);

    layerList_ = new QListWidget(this);
    layerList_->setToolTip(QStringLiteral("待确认图层：显示图层、变更 ID 与来源客户端"));
    root->addWidget(new QLabel(QStringLiteral("待确认图层"), this));
    // 列表为弹性区（stretch=1）：面板高度不足时先压缩列表，
    // 保证底部按钮组不被挤出视口。
    root->addWidget(layerList_, 1);

    logView_ = new QPlainTextEdit(this);
    logView_->setReadOnly(true);
    logView_->setMaximumBlockCount(200);
    root->addWidget(new QLabel(QStringLiteral("协同记录"), this));
    root->addWidget(logView_, 1);

    connect(connectButton, &QPushButton::clicked, this, &CollabPanel::onConnect);
    connect(refreshButton, &QPushButton::clicked, this, &CollabPanel::onRefresh);
    connect(applyButton, &QPushButton::clicked, this, &CollabPanel::onApplyFormal);
    connect(submitButton, &QPushButton::clicked, this, &CollabPanel::onSubmit);
    connect(confirmButton, &QPushButton::clicked, this, &CollabPanel::onConfirm);
    connect(rejectButton, &QPushButton::clicked, this, &CollabPanel::onReject);
    connect(transferButton, &QPushButton::clicked, this, &CollabPanel::onTransfer);
    connect(exportButton, &QPushButton::clicked, this, &CollabPanel::onExport);
}

CollabPanel::~CollabPanel() = default;

void CollabPanel::appendLog(const QString& line) {
    if (logView_) logView_->appendPlainText(line);
}

void CollabPanel::report(const QString& operation,
                         const sketchcad::collab::CollabResult& result) {
    // M13：错误文案本地化——中文源串经 I18n::t 在英文模式转为英文，
    // 不再向用户暴露 NetworkError/Conflict 等内部枚举名。
    const QString statusText = I18n::t(QString::fromUtf8(
        sketchcad::collab::statusTextZh(result.status)));
    appendLog(QStringLiteral("[%1] %2: %3")
                  .arg(statusText, operation, QString::fromStdString(result.message)));
}

void CollabPanel::renderLayers(
    const std::vector<sketchcad::collab::PendingLayer>& layers) {
    if (!layerList_) return;
    layerList_->clear();
    for (const auto& layer : layers) {
        const QString changeId = layer.changeIds.empty()
                                     ? QString()
                                     : QString::fromStdString(layer.changeIds.front());
        auto* item = new QListWidgetItem(
            QStringLiteral("图层 %1 | 变更 %2 | 来源 %3")
                .arg(QString::fromStdString(layer.layerId), changeId,
                     QString::fromStdString(layer.ownerClientId)));
        item->setData(Qt::UserRole, changeId);
        item->setToolTip(QString::fromStdString(layer.displayName));
        layerList_->addItem(item);
    }
}

void CollabPanel::renderAudit(
    const std::vector<sketchcad::collab::AuditRecord>& records) {
    appendLog(QStringLiteral("审计记录 %1 条").arg(records.size()));
    for (const auto& record : records) {
        appendLog(QStringLiteral("  %1 | %2 | %3 | %4")
                      .arg(QString::fromStdString(record.auditId),
                           actionName(record.action),
                           QString::fromStdString(record.actorUserId),
                           QString::fromStdString(record.detail)));
    }
}

void CollabPanel::onConnect() {
    sketchcad::collab::CollabSessionInfo session;
    session.sessionId = config_.sessionId;
    session.drawingId = config_.drawingId;
    session.role = sketchcad::collab::SessionRole::Editor;
    sketchcad::collab::UserIdentity user;
    user.clientId = config_.clientId;
    const auto result = adapter_->joinSession(session, user);
    report(QStringLiteral("加入共享图纸"), result);
    if (result.ok()) onRefresh();
}

void CollabPanel::onRefresh() {
    sketchcad::collab::DrawingVersion version;
    const auto fetched = adapter_->fetchFormalDrawing(config_.sessionId, version);
    report(QStringLiteral("拉取正式图纸"), fetched);
    const auto context = adapter_->uiContext();
    statusLabel_->setText(
        QStringLiteral("会话 %1 | 图纸 %2 | 版本 r%3 | 主客户端 %4")
            .arg(context.sessionId, context.drawingId)
            .arg(context.revision)
            .arg(context.mainClientId.isEmpty() ? QStringLiteral("未指定")
                                                : context.mainClientId));

    std::vector<sketchcad::collab::PendingLayer> layers;
    const auto listed = adapter_->listPendingLayers(config_.sessionId, layers);
    report(QStringLiteral("查询待确认图层"), listed);
    if (listed.ok()) renderLayers(layers);

    std::vector<sketchcad::collab::AuditRecord> records;
    const auto audited = adapter_->queryAudit(config_.sessionId, records);
    report(QStringLiteral("查询审计"), audited);
    if (audited.ok()) renderAudit(records);
}

void CollabPanel::onApplyFormal() {
    std::string geometry;
    const auto fetched = adapter_->fetchFormalGeometry(config_.sessionId, geometry);
    report(QStringLiteral("载入正式几何"), fetched);
    if (!fetched.ok()) return;
    QString error;
    if (!applier_(QByteArray::fromStdString(geometry), &error)) {
        appendLog(QStringLiteral("[FAIL] 载入正式几何到桌面文档失败：%1").arg(error));
        return;
    }
    appendLog(QStringLiteral("[PASS] 桌面文档已切换到服务端正式版本"));
}

void CollabPanel::onSubmit() {
    if (!snapshot_) {
        appendLog(QStringLiteral("[FAIL] 未配置当前文档快照提供器"));
        return;
    }
    const QByteArray bytes = snapshot_();
    const std::string payload = QString::fromUtf8(bytes).toStdString();
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);

    sketchcad::collab::PendingChange change;
    change.changeId = ("desk-change-" + token.toStdString());
    change.authorClientId = config_.clientId;
    change.layerId = "desktop-layer-" + config_.clientId;
    change.payload = payload;
    change.idempotencyKey = ("desk-idem-" + token.toStdString());

    std::string changeId;
    const auto submitted = adapter_->submitPendingChange(config_.sessionId, change, changeId);
    report(QStringLiteral("提交待确认变更"), submitted);
    if (submitted.ok()) onRefresh();
}

void CollabPanel::onConfirm() {
    const QString changeId = selectedChangeId(layerList_);
    if (changeId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("协同"),
                                 QStringLiteral("请先选择一个待确认图层"));
        return;
    }
    const auto context = adapter_->uiContext();
    sketchcad::collab::MainClientInfo reviewer;
    reviewer.clientId = context.clientId.toStdString();
    reviewer.userId = context.userId.toStdString();
    report(QStringLiteral("确认变更"),
           adapter_->confirmChange(config_.sessionId, changeId.toStdString(), reviewer));
    onRefresh();
}

void CollabPanel::onReject() {
    const QString changeId = selectedChangeId(layerList_);
    if (changeId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("协同"),
                                 QStringLiteral("请先选择一个待确认图层"));
        return;
    }
    const auto context = adapter_->uiContext();
    sketchcad::collab::MainClientInfo reviewer;
    reviewer.clientId = context.clientId.toStdString();
    reviewer.userId = context.userId.toStdString();
    report(QStringLiteral("拒绝变更"),
           adapter_->rejectChange(config_.sessionId, changeId.toStdString(), reviewer));
    onRefresh();
}

void CollabPanel::onTransfer() {
    bool accepted = false;
    const QString newClientId = QInputDialog::getText(
        this, QStringLiteral("移交主客户端"), QStringLiteral("新客户端 ID:"),
        QLineEdit::Normal, QString(), &accepted);
    if (!accepted || newClientId.isEmpty()) return;
    const QString newUserId = QInputDialog::getText(
        this, QStringLiteral("移交主客户端"), QStringLiteral("新用户 ID:"),
        QLineEdit::Normal, adapter_->uiContext().userId, &accepted);
    if (!accepted || newUserId.isEmpty()) return;

    sketchcad::collab::MainClientInfo next;
    next.clientId = newClientId.toStdString();
    next.userId = newUserId.toStdString();
    report(QStringLiteral("移交主客户端"),
           adapter_->transferMainClient(config_.sessionId, next));
    onRefresh();
}

void CollabPanel::onExport() {
    const auto context = adapter_->uiContext();
    const QString destination = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出正式版本"), QStringLiteral("formal-version.json"),
        QStringLiteral("JSON 文件 (*.json)"));
    if (destination.isEmpty()) return;

    sketchcad::collab::ExportRequest request;
    request.drawingId = context.drawingId.toStdString();
    request.revision = static_cast<int64_t>(context.revision);
    request.format = sketchcad::collab::ExportFormat::Json;
    request.destination = destination.toStdString();
    request.requestedBy = context.userId.toStdString();
    report(QStringLiteral("导出正式版本"),
           adapter_->requestExport(config_.sessionId, request));
}

}  // namespace SketchCAD
