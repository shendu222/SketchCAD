#pragma once
#include <QDialog>
#include <QHash>
#include <QVariant>
#include <QString>

class QTreeWidget;
class QTreeWidgetItem;
class QStackedWidget;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QLineEdit;
class QPushButton;
class QGroupBox;
class QLabel;

namespace SketchCAD {

class AppSettings;

// 统一「选项」对话框：左侧分类树 + 右侧表单。
//
// 交互契约：
//   * [应用]/[确定] 把表单写入 AppSettings（逐键 setValue → settingChanged 信号
//     → 主窗口即时生效，即"预览"）；
//   * [取消] 用打开时的快照逐键写回（走同一信号通道）——本次会话内的即时预览
//     改动全部回滚，包括已点过「应用」的；
//   * [重置为默认值] 仅把表单控件置回默认值（草稿态），须再点 [确定]/[应用]
//     才真正生效；点击时二次确认。
//   * 应用/回滚后检查底层写入状态，失败弹窗提示（禁止静默失败）。
class OptionsDialog : public QDialog {
    Q_OBJECT
public:
    explicit OptionsDialog(AppSettings* settings, QWidget* parent = nullptr);
    // 打开时定位到指定分类页（如"数据库"/"协同设计"），供菜单统一入口跳转
    void selectPage(const QString& title);

signals:
    // 数据库配置被本对话框内「保存并连接」修改后发出，供主窗口刷新状态栏 / 菜单可用态
    void databaseConfigChanged();

private slots:
    void onApply();
    void onCancel();
    void onResetDefaults();
    void onDbDriverChanged(int index);
    void onDbBrowse();
    void onDbTest();
    void onDbSave();
    void onCollabSave();

private:
    QWidget* buildGeneralPage();
    QWidget* buildDisplayPage();
    QWidget* buildFilesPage();
    QWidget* buildAutosavePage();
    QWidget* buildPrintPage();
    QWidget* buildUserPage();
    QWidget* buildPrivacyPage();
    QWidget* buildDatabasePage();
    QWidget* buildAiPage();            // AI 自然语言助手（云端/本地/离线可切换）
    QWidget* buildCollabPage();        // 协同设计（API 地址/账号/会话 + 协同数据库）
    void addPage(const QString& title, QWidget* page);

    void loadDbPage();                  // 控件 <- DrawingDb 当前连接信息
    void refreshDbStatus();            // 刷新「数据库」页状态标签
    void loadCollabPage();              // 控件 <- collab_adapter.json + DbConfigManager.collab

    void loadWidgets();                 // 控件 <- AppSettings 当前值
    void loadWidgetsFromDefaults();     // 控件 <- 默认值（重置草稿，不落盘）
    void collectWidgets();              // 控件 -> AppSettings（逐键 setValue）
    bool applyAndCheck();               // collect + sync + 失败弹窗；返回是否无错
    void warnWriteFailed();
    static QWidget* formWrap(QWidget* inner);   // 页面统一外边距

    AppSettings* s_ = nullptr;
    QTreeWidget* catTree_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QPushButton* btnOk_ = nullptr;
    QPushButton* btnCancel_ = nullptr;
    QPushButton* btnApply_ = nullptr;
    QPushButton* btnReset_ = nullptr;

    // 打开时的全键快照：取消回滚的基线（覆盖"应用过再取消"的会话预览回滚）
    QHash<QString, QVariant> snapshot_;

    // 常规
    QComboBox* langBox_ = nullptr;
    QSpinBox* recentSpin_ = nullptr;
    QSpinBox* undoDepthSpin_ = nullptr;
    QCheckBox* chkUndoDelta_ = nullptr;   // 撤销差量化开关（默认开）
    // 显示
    QCheckBox* chkGrid_ = nullptr;
    QCheckBox* chkSnap_ = nullptr;
    QDoubleSpinBox* stepSpin_ = nullptr;
    QCheckBox* chkOrtho_ = nullptr;
    QCheckBox* chkDyn_ = nullptr;
    QCheckBox* chkLwd_ = nullptr;
    QCheckBox* chkGpu_ = nullptr;
    QCheckBox* chkOff_ = nullptr;
    // 界面主题（内置亮/暗切换）
    QComboBox* themeBox_ = nullptr;
    // 文件位置
    QLineEdit* saveDirEdit_ = nullptr;
    QLineEdit* tmplEdit_ = nullptr;
    // DWG 转换组件路径覆盖（空 = 默认查找 tools/dwg 或环境变量）
    QLineEdit* dwgToolsEdit_ = nullptr;
    // 自动保存
    QComboBox* intervalBox_ = nullptr;
    QSpinBox* backupSpin_ = nullptr;
    QSpinBox* diskSpin_ = nullptr;
    // 打印
    QComboBox* printerBox_ = nullptr;
    // 用户
    QLineEdit* userNameEdit_ = nullptr;
    QLineEdit* companyEdit_ = nullptr;
    // 隐私
    QCheckBox* chkTelemetry_ = nullptr;

    // AI 自然语言助手（云端/本地/离线可切换）
    QComboBox* aiEnabledBox_   = nullptr;   // 总开关：开/关
    QComboBox* aiProviderBox_   = nullptr;   // cloud / local / mock
    QLineEdit* aiBaseUrlEdit_   = nullptr;   // OpenAI 兼容 base（含 /v1）
    QLineEdit* aiApiKeyEdit_    = nullptr;
    QLineEdit* aiModelEdit_     = nullptr;
    QCheckBox* aiAutoExecChk_   = nullptr;   // 非破坏性命令是否自动执行
    QSpinBox*  aiMaxTokensSpin_ = nullptr;

    // 数据库（独立于 AppSettings：连接信息存本地 JSON 配置文件，由 DrawingDb 管理）
    QComboBox* dbTypeBox_      = nullptr;
    QGroupBox* dbSqliteGroup_  = nullptr;
    QLineEdit* dbFileEdit_     = nullptr;
    QGroupBox* dbMysqlGroup_   = nullptr;
    QLineEdit* dbHostEdit_     = nullptr;
    QLineEdit* dbPortEdit_     = nullptr;
    QLineEdit* dbNameEdit_     = nullptr;
    QLineEdit* dbUserEdit_     = nullptr;
    QLineEdit* dbPassEdit_     = nullptr;
    QLabel*    dbStatusLabel_  = nullptr;
    QLabel*    dbDriverHintLabel_ = nullptr;   // MySQL 驱动缺失时的提示（默认隐藏）

    // 协同设计（保存至 config/collab_adapter.json + 统一数据库配置 collab 段）
    QCheckBox* collabEnableChk_  = nullptr;
    QLineEdit* collabApiEdit_    = nullptr;
    QLineEdit* collabUserEdit_   = nullptr;
    QLineEdit* collabPassEdit_   = nullptr;
    QLineEdit* collabClientEdit_ = nullptr;
    QLineEdit* collabDrawingEdit_= nullptr;
    QLineEdit* collabSessionEdit_= nullptr;
    QCheckBox* collabDbEnableChk_= nullptr;
    QLineEdit* collabDbHostEdit_ = nullptr;
    QLineEdit* collabDbPortEdit_ = nullptr;
    QLineEdit* collabDbNameEdit_ = nullptr;
    QLineEdit* collabDbUserEdit_ = nullptr;
    QLineEdit* collabDbPassEdit_ = nullptr;
    QPushButton* collabSaveBtn_  = nullptr;
};

} // namespace SketchCAD
