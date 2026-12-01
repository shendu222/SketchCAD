#pragma once

#include <QByteArray>
#include <QWidget>
#include <functional>
#include <memory>
#include <vector>

#include "collab/HttpCollabAdapter.h"

class QLabel;
class QListWidget;
class QPlainTextEdit;

namespace SketchCAD {

// 桌面协同面板：只在启用协同配置时由 MainWindow 创建，核心绘图路径不依赖本类。
class CollabPanel : public QWidget {
    Q_OBJECT
public:
    using SnapshotProvider = std::function<QByteArray()>;
    using GeometryApplier = std::function<bool(const QByteArray&, QString*)>;

    CollabPanel(const sketchcad::collab::CollabRuntimeConfig& config,
                SnapshotProvider snapshot, GeometryApplier applier,
                QWidget* parent = nullptr);
    ~CollabPanel() override;

private slots:
    void onConnect();
    void onRefresh();
    void onApplyFormal();
    void onSubmit();
    void onConfirm();
    void onReject();
    void onTransfer();
    void onExport();

private:
    void appendLog(const QString& line);
    void report(const QString& operation, const sketchcad::collab::CollabResult& result);
    void renderLayers(const std::vector<sketchcad::collab::PendingLayer>& layers);
    void renderAudit(const std::vector<sketchcad::collab::AuditRecord>& records);

    sketchcad::collab::CollabRuntimeConfig config_;
    std::unique_ptr<sketchcad::collab::HttpCollabAdapter> adapter_;
    SnapshotProvider snapshot_;
    GeometryApplier applier_;
    QLabel* statusLabel_ = nullptr;
    QListWidget* layerList_ = nullptr;
    QPlainTextEdit* logView_ = nullptr;
};

}  // namespace SketchCAD
