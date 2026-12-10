#pragma once
#include <QMainWindow>
#include <QJsonObject>
#include <QHash>
#include <QRectF>
#include <QList>
#include <QVector>
#include <QPair>
#include <QString>
#include <QColor>
#include "ui/LayerPanel.h"   // LayerPanel 定义（位于 namespace SketchCAD），供 layerPanel_ 成员使用
#include "ui/StandardsPanel.h"  // StandardsPanel 定义（位于 namespace SketchCAD），供 standardsPanel_ 成员使用
#include "ui/ConstraintBar.h" // ConstraintBar 定义（约束栏面板，需求③④）
#include "ui/DesignCenterPanel.h" // DesignCenterPanel 定义（设计中心侧栏，供 designPanel_ 成员使用）
#include "core/Vec.h"        // Vec3（onCanvasPointPicked 槽签名需要）
#include "core/FeatureMenu.h" // P1~P9 功能菜单与准入（目录单一数据源 + 条件评估）
#include "core/Section.h"    // SectionStyle / SectionLoopSet（剖面填充点选模式的样式与缓存）
#include "ui/PrintEngine.h"  // PrintSettings（打印/出图设置，同时充当布局定义）
#include "ui/MTextDialog.h"       // MTEXT 多行文字对话框（双击编辑/菜单入口共用）
#include "ui/StyleManagerDialog.h" // STYLE 文字样式管理器对话框
#include "core/Clipboard.h"      // clipboard::Payload（剪贴板粘贴拾取状态成员需要）
#include "core/StdPartInstance.h" // 标准件参数实例 JSON（类型/参数/定位）
#include "core/CadFormats.h"      // cadfmt::DxfVersion / DxfExportOptions（导出 DXF 版本选择）
#include "core/AutoSave.h"        // AutoSave::Snapshot（恢复流程的方法签名需要完整类型）
#include "ui/DocTab.h"            // DocManager / DocSession（多文档标签会话）

class QDockWidget;
class QResizeEvent;
class QToolBar;
class QAction;
class QActionGroup;
class QMenu;
class QComboBox;
class QToolButton;
class QLabel;
class QDoubleSpinBox;
class QSpinBox;
class QTabBar;
class QStackedWidget;

namespace SketchCAD {
class SketchModel;
class CommandInterpreter;
class ScriptHost;
class PluginManager;
class GraphicsView;
class BomTree;
class ElementPanel;
class PropertyPanel;
class LogPanel;
class CommandLine;
class StatusBar;
class RulerWidget;
class Element;
class ArrayDialog;
class InsertBlockDialog;
class CreateBlockDialog;
class BlockManagerDialog;
class GroupManagerDialog;   // 编组管理器（GROUP）
class StdPartTemplateDialog; // 【绘图>标准件】标准件模板库对话框
class QSelectDialog;        // 快速选择（QSELECT）
class FilterDialog;         // 过滤器（FILTER）
struct SheetSpec;
struct SheetFrameOptions;   // core/SheetSpec.h：【新建图框】图框生成选项
enum class TitleBlockStyle : int;   // core/SheetSpec.h：标题栏样式（Standard/None）
class AppSettings;          // 全局设置（AppSettings.h 仍需在 cpp 中包含）
class RecentFiles;          // 最近文件 MRU（core/RecentFiles.h 在 cpp 中包含）
class OptionsDialog;        // 统一「选项」对话框（ui/OptionsDialog.h 在 cpp 中包含）
class ModelMediator;        // 模型↔面板中介者（多文档切换时 rewire）
class DbDrawingsDialog;     // 数据库绘图记录/模板对话框（ui/DbDrawingsDialog.h 在 cpp 中包含）
class DbConfigDialog;       // 数据库配置对话框（ui/DbConfigDialog.h 在 cpp 中包含）
class NlAssistant;          // AI 自然语言助手编排层（ai/NlAssistant.h 在 cpp 中包含）
class AppContextProvider;   // 文档状态采集（ai/AppContextProvider.h 在 cpp 中包含）
class LlmProvider;         // LLM 后端抽象（ai/LlmProvider.h 在 cpp 中包含）
class AiAssistantPanel;     // AI 对话面板（ui/AiAssistantPanel.h 在 cpp 中包含）

// 主窗口：菜单栏、工具条、三栏 dock 布局、面板联动、文件 IO
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

    // "对齐方式"字符串 → modify::makeAlign 的 kind 整数：
    //   left / centerx / right / topy / centery / bottom → 0/1/2/3/4/5
    static int kindIndexFromName(const QString& k);

private:
    // 工具条分组：{分组标题, 该组的 QAction 列表}。
    // 工具条与「草图绘制」菜单复用同一批 QAction 指针，所以图标、快捷键、
    // 互斥勾选状态天然一致，改一处两处同步，不存在"菜单和工具条不同步"的问题。
    using ActionGroupList = QList<QPair<QString, QList<QAction*>>>;

    QDockWidget *bomDock_, *elemDock_, *propDock_, *logDock_, *cmdDock_, *layerDock_, *constraintDock_;
    QDockWidget* designDock_;                 // 设计中心（符号库浏览/插入）侧栏
    LayerPanel* layerPanel_;
    StandardsPanel* standardsPanel_ = nullptr;   // 工程制图合规检查面板（STDCHECK 结果）
    QDockWidget*   standardsDock_ = nullptr;
    class CollabPanel* collabPanel_ = nullptr;    // P9-06 协同面板（仅启用协同时创建）
    QDockWidget* collabDock_ = nullptr;
    // 模块化标签容器：左栏 BOM树/图元/图层，右栏 属性/AI助手/协同设计
    class QTabWidget* leftTabs_ = nullptr;
    class QTabWidget* rightTabs_ = nullptr;
    DesignCenterPanel* designPanel_;          // 设计中心面板（块表树 + 外部块库）
    StdPartTemplateDialog* stdTplDialog_ = nullptr; // 标准件模板库对话框（非模态，状态保留）
    class StdPartTemplatePanel* stdTplPanel_ = nullptr; // 对话框内嵌面板（供既有槽复用）
    bool stdPartPickPending_ = false;          // 标准件「画布拾取插入位置」等待用户点击
    QVariantMap stdPartPendingParams_;         // 点击时使用的面板参数快照
    StdPartPlacement stdPartPendingPlacement_;
    QString stdPartPendingTemplateId_;
    ConstraintBar* constraintBar_;   // 约束栏面板（展示选中图元的约束与状态）
    // 工具条拆成两行，避免单行过长导致按钮被截断/挤压缩水/溢出窗口：
    //   toolbar_  = 第一行「草图工具」：选择 / 图元 / 曲线 / 标注 / 修改
    //   toolbar2_ = 第二行「样式与视图」：编辑 / 样式 / 视图 / 工作平面
    // 两者共用同一批 QAction，因此图标、提示、启用态、点击事件完全不受拆分影响。
    QToolBar* toolbar_  = nullptr;
    QToolBar* toolbar2_ = nullptr;
    QList<QToolBar*> customToolbars_;   // 由 CUIx 生成的自定义工具条（applyCui 时整体重建）
    QHash<QString, QAction*> toolActions_;   // 工具 id -> 工具条按钮（用于同步高亮）
    ActionGroupList drawGroups_;             // 绘图类工具（供菜单复用）
    ActionGroupList editGroups_;             // 编辑/视图类即时命令（供菜单复用）
    QAction*     actChain_   = nullptr;      // 连续直线模式开关
    QComboBox*   widthBox_   = nullptr;      // 线宽下拉
    QComboBox*   styleBox_   = nullptr;      // 线型下拉
    QComboBox*   stdBox_     = nullptr;      // 标注标准切换（GB/T 4458 ↔ ISO 129）
    QToolButton* colorBtn_   = nullptr;      // 颜色按钮
    QMenu*       widthMenu_  = nullptr;      // 菜单里的线宽子菜单
    QMenu*       colorMenu_  = nullptr;      // 菜单里的颜色子菜单
    QMenu*       dimMenu_    = nullptr;      // 菜单里的尺寸标注子菜单
    QList<QAction*> widthActs_, colorActs_;  // 子菜单项（用于勾选同步）
    QList<QAction*> dimActs_;                // 各类尺寸标注工具（不占工具条空间）

    SketchModel* model_;   // 当前活动文档的模型（多文档切换时指向活动 DocSession 的模型）
    CommandInterpreter* interp_;
    ScriptHost* scriptHost_ = nullptr;   // 脚本宿主（二次开发：JS/Python/VBA 扩展）
    PluginManager* pluginManager_ = nullptr;   // 插件管理器（原生 SDK 二次开发）
    QMenu*       pluginLoadedSub_ = nullptr;   // 「已加载插件」动态子菜单
    GraphicsView* view_;   // 当前活动文档的视图（每文档一个 GraphicsView，随页栈切换）

    // ---- 多文档标签（DocTab）----
    // 单一真相源 = 每个 DocSession 各持一份 SketchModel（禁止全局单例模型）；
    // model_/view_ 只是「活动文档」的借用指针，切换文档时重绑全部消费者。
    DocManager*     docs_      = nullptr;   // 会话表（纯逻辑层，可离线直测）
    QTabBar*        docTabs_   = nullptr;   // 标签条（可拖拽重排 + 关闭按钮）
    QStackedWidget* viewStack_ = nullptr;   // 页栈：每文档一页（标尺十字 + 视图）
    ModelMediator*  mediator_  = nullptr;   // 面板接线中介者（rewire 换绑活动文档）
    // 一页 = 页面容器 + 该文档的视图与标尺（标尺须随视图成对切换）
    struct DocPage { QWidget* page = nullptr; GraphicsView* view = nullptr;
                  RulerWidget* hRuler = nullptr; RulerWidget* vRuler = nullptr; };
    QHash<const DocSession*, DocPage> docPages_;
    // 活动文档的信号连接清单（hookActiveDoc 统一登记；切换前统一断开，防旧模型串扰）
    QList<QMetaObject::Connection> modelConns_, viewConns_;
    QToolButton* btnOrtho_ = nullptr;   // 状态栏「正交」按钮（连接随文档换，按钮本体常驻）
    QToolButton* btnSnap_  = nullptr;   // 状态栏「捕捉」按钮
    QAction* aPolar_ = nullptr;         // 菜单「极轴」勾选态（连接随文档换）
    QAction* aOtrack_ = nullptr;        // 菜单「对象追踪」勾选态
    QAction* aGrid_  = nullptr;         // 菜单「显示栅格」勾选态

    PrintSettings currentPrintSettings_;   // 当前打印/出图设置（可由「打印设置」对话框修改并持久化）

    // P0-01：另存为 DXF 时选用的版本（默认 R12，逐字节兼容旧档）；导出菜单与 CLI 各自独立传版本
    cadfmt::DxfExportOptions dxfSaveOptions_;

    // 参数输入条控件
    QWidget*      paramBar_   = nullptr;
    QDoubleSpinBox* sbAngle_  = nullptr;
    QDoubleSpinBox* sbLength_ = nullptr;
    QDoubleSpinBox* sbSpacing_= nullptr;
    QSpinBox*     sbCount_    = nullptr;
    QComboBox*   paramStyleBox_ = nullptr;  // 参数输入条上的线型下拉
    QLabel*       paramHint_  = nullptr;
    QLabel*       lblAngle_   = nullptr;  // "角度" / 圆模式时隐藏
    QLabel*       lblLength_  = nullptr;  // "长度" / 圆模式时改为 "半径"
    QLabel*       lblCount_   = nullptr;  // "条数" / 多边形模式时改为 "边数"
    QLabel*       lblSpacing_ = nullptr;  // "间隔" / 多边形模式时隐藏

    BomTree* bom_;
    ElementPanel* elemPanel_;
    PropertyPanel* propPanel_;
    LogPanel* logPanel_;
    CommandLine* cmdLine_;
    StatusBar* statusBar_;
    // ---- 数据库绘图存储（启动静默连接；失败降级为纯文件存储）----
    QLabel*      dbStatusLabel_ = nullptr;   // 状态栏数据库连接状态标签
    QMenu*       dbMenu_ = nullptr;          // 「数据库」顶级菜单
    // 「数据库配置」始终可点（即使连接失败也要能打开修正配置）；
    // 下列三个依赖连接的操作，未连接时禁用。
    QAction*     dbActRecords_ = nullptr;    // 绘图记录...
    QAction*     dbActSaveDb_  = nullptr;    // 保存当前图纸到数据库...
    QAction*     dbActTmpl_    = nullptr;    // 另存当前图纸为模板...
    DbDrawingsDialog* dbDlg_ = nullptr;      // 数据库绘图记录对话框（懒构造，单例复用）
    DbConfigDialog*  dbCfgDlg_ = nullptr;     // 数据库配置对话框（懒构造，单例复用）
    // ---- 崩溃不丢稿：自动保存 + 恢复 ----
    // autoSave_ 持有定时器与快照逻辑（core/AutoSave）；appSettings_ 持配置（HKCU）。
    // 快照字节提供者 = model_->toDrawingBytes()（与写盘同一序列化入口）。
    AutoSave*    autoSave_ = nullptr;
    AppSettings* appSettings_ = nullptr;
    bool recovering_ = false;   // 恢复流程中：抑制「操作计数」与自动保存，避免刚读档就被覆盖

    // ---- AI 自然语言助手（LLM 嵌入；云端/本地/离线可切换）----
    // 编排层 NlAssistant 在 appSettings_ 就绪后由 initAiAssistant() 构建；
    // 对话面板 AiAssistantPanel 在 buildDocks() 构建并停靠（初始隐藏，菜单/面板开关唤起）。
    NlAssistant*        aiAssistant_ = nullptr;     // 编排层（LLM ⇄ 工具 ⇄ interp_->execute 循环）
    AppContextProvider* aiCtx_       = nullptr;     // 文档状态采集（选择/图层/最近命令）
    LlmProvider*       aiProvider_  = nullptr;     // 当前 LLM 后端（按 ai/provider 设置创建）
    AiAssistantPanel*   aiPanel_     = nullptr;     // 对话面板（展示 + 采集）
    QDockWidget*       aiDock_       = nullptr;     // 面板停靠容器
    QString            aiProviderType_;            // 当前后端类型（cloud/local/mock），用于热替换判定

    // ---- 应用级配置持久化 + 最近文件 ----
    QMenu* recentMenu_ = nullptr;        // 文件 > 最近打开（动态子菜单）
    RecentFiles* recent_ = nullptr;      // 最近文件 MRU（路径+时间+pin；存储在 AppSettings）
    static bool s_recentPersistEnabled;  // 自测置 false：离屏测试不写注册表
    RulerWidget* hRuler_ = nullptr;   // 顶部水平标尺
    RulerWidget* vRuler_ = nullptr;   // 左侧垂直标尺
    ArrayDialog* activeArrayDialog_ = nullptr;   // 当前打开的阵列对话框（用于视图拾取回填）

    // 镜像（点 / 线）交互状态机：选中图元 → 点「镜像」→ 选基准 → 自动生成镜像副本
    bool mirrorPending_ = false;   // 处于镜像基准拾取阶段
    bool mirrorIsPoint_  = false;  // true=点镜像；false=线镜像
    bool mirrorP1Valid_  = false;  // 线镜像：第一点已拾取
    Vec3 mirrorP1_;                // 线镜像：已拾取的第一点

    // 剪贴板（copybase / pasteclip / pasteblock）交互状态：
    //   copybase —— 拾取一个基点后按基点复制到剪贴板；
    //   粘贴     —— 拾取一个落点，把剪贴板基点对齐到该点后落盘。
    bool clipBasePending_ = false;          // 正在拾取 copybase 基点
    bool clipPastePending_ = false;         // 正在拾取粘贴落点
    bool clipPasteAsBlock_ = false;         // 粘贴落点拾取完成后是否转为块引用（pasteblock）
    clipboard::Payload clipPastePayload_;   // 粘贴阶段暂存的剪贴板载荷

    // ---- 剖面填充（区域拾取模式）状态 ----
    SectionStyle   sectionStyle_;            // 最近一次使用的剖面样式（点选填充复用）
    SectionLoopSet pickLoops_;               // 全图闭环集合缓存（惰性重建，避免逐帧解析）
    bool           pickLoopsValid_ = false;  // 缓存是否有效（模型变化 / 重新进入模式后失效）
    int            pickHlLoop_ = -2;         // 当前高亮的闭环下标（-2 = 尚未计算）

    void buildMenu();
    void rebuildMenusForLanguage();           // 语言切换即刻生效：卸旧菜单 → buildMenu 重跑 tr()
    // 语言切换的整体刷新：重建菜单栏 + 工具栏 + Dock 标题 + 参数栏/状态栏/命令行标签。
    // installTranslator 会广播 QEvent::LanguageChange，changeEvent 收到后调这里，
    // 使所有常驻 UI 文本立即按新语言重新求值，无需重启。
    void retranslateUi();
    void changeEvent(QEvent* event) override;  // 捕获 LanguageChange → retranslateUi
    // ---- P1~P9 功能菜单与准入（FeatureMenu 目录驱动）----
    // 菜单注册：buildMenu 内由 featureCatalog() 生成「扩展工具」顶层菜单
    // （9 个 P 分组子菜单），QAction 集中登记到 featureActs_；
    // 条件评估：QMenu::aboutToShow + 选择集变更 → updateFeatureMenuState()
    // 逐项 evaluateFeature → setEnabled(av.enabled)，禁用项 statusTip/toolTip
    // 回显原因（交互反馈：悬停即知缺什么）；
    // 触发分发：onFeatureTriggered 单一入口 → 各功能处理器（库调用 + model_->log 反馈）。
    QVector<QPair<FeatureId, QAction*>> featureActs_;
    void updateFeatureMenuState();
    void onFeatureTriggered(FeatureId id);
    // 共享辅助（生成器统一落盘路径）
    std::vector<Element> selectedRefElements() const;          // 选择集图元（保序）
    Vec3 selectionAnchorOrViewCenter() const;                  // 锚点：选中包围盒中心 → 视图中心
    QVector<QRectF> frameRectsInDrawing() const;               // 图框层矩形（拆分/排图输入）
    int  insertGeneratedElements(const std::vector<Element>& parts,
                                 const QString& undoLabel);    // beginEdit + Quiet 统一插入
    // 各功能处理器（准入已过 + 库层双保险）
    void insertCenterLineFor(CenterLineKind kind);             // P1
    void openBomTableDialog();                                 // P2
    void insertSymbolAtAnchor(const QString& symbolName);      // P3
    void insertPartAtAnchor(const QString& partId, const QString& title); // P4/P5
    void insertViewToolSymbol(FeatureId id);                   // P6
    void showSectionPropsOfSelection();                        // P7
    void estimateMassOfSelection();                            // P7
    void runBatchBomAnalysis();                                // P7
    void openVariableTableDialog();                            // P8
    void runSplitDrawing();                                    // P9
    void runPackDrawings();                                    // P9
    void runBatchSign();                                       // P9
    void runV2v3();                            // P3D-09：二维转三维（第 33 项——v2v3d 命令族委托）
    void openCommandPalette();                // 命令面板（Ctrl+Shift+P）：模糊搜索 → Enter 执行
    void showAiPanel();                       // 恢复/打开 AI 助手面板：显示右栏 dock、切到 AI 页、聚焦输入（可重入，关闭后均可再打开）
    void auditShortcutConflicts();            // 启动自检：扫描重复快捷键绑定，warn 日志提示
    // 崩溃可复现诊断包：启动提示 + 一键导出（打包/隐私逻辑在 core/DiagBundle 与 Telemetry）
    void maybeShowPrivacyNotice();            // 首启动一次性明示（遥测默认关/诊断包零外发）
    void showAbnormalExitNotice();            // 上次异常退出 → 发送诊断包 / 查看日志 / 忽略
    void exportDiagnosticBundle();            // 组装图纸元信息（仅计数）→ DiagnosticsDialog
    QVariantMap drawingDiagnosticsMeta() const; // 图纸元信息（不含几何/文本内容）
    void buildSketchMenu(QMenu* m);           // 【草图绘制】菜单：镜像工具条全部绘图工具
    void buildLineMenu(QMenu* m);             // 【直线】菜单：直线绘制方式的中文二级子菜单
    void buildXlineMenu(QMenu* m);            // 【构造线】菜单：XLINE 六种绘制方式
    void buildCircleMenu(QMenu* m);           // 【圆】菜单：圆形绘制方式的中文二级子菜单
    void buildArcMenu(QMenu* m);              // 【圆弧】菜单：圆弧绘制方式的中文二级子菜单
    void buildPolyMenu(QMenu* m);             // 【多边形】菜单：多边形绘制方式的中文二级子菜单
    void buildSplineMenu(QMenu* m);           // 【样条】菜单：样条曲线绘制方式的中文二级子菜单
    void buildToolbar();
    // 统一单行工具条的外观（图标尺寸/按钮风格/内边距/间距/停靠约束）。
    // 两行都走这个函数，保证拆分后"两行看起来是同一条工具条"。
    static void applyToolBarLook(QToolBar* tb);
    // 统一按钮最小宽度：1~2 个汉字的按钮（圆/删除/XY…）宽度一致，排列整齐；
    // 更长的按钮（样条编辑）自然变宽，不会被截断。
    static void uniformButtonWidth(QToolBar* tb);
    void buildParamBar();                     // 工具条下方的参数输入条（角度/长度、平行间隔/条数）
    void updateParamBarForTool(const QString& t);  // 按当前命令启停参数输入条字段并给提示
    void applyUnitsToParamBar();              // 单位口径 → 参数条后缀与显示值（unitsChanged 时刷新）

    // ---- UI 工厂方法（Factory Pattern）----
    // 子模式定义：中文名、工具 ID、提示文本。直线/圆形子模式的唯一数据源。
    // instant=true 表示该项不是「可停留的工具模式」，而是点击即执行的一次性命令
    // （如 全选/全部不选/反选）：不进入互斥组、不高亮、不改变当前活动工具。
    struct ToolSubMode { QString zh; QString id; QString tip; bool instant = false; QString icon = QStringLiteral(""); };
    // icon：可选的菜单/子项图标 id（见 icons::make）。留空则不设置图标，
    // 保持既有下拉菜单（直线/圆等）的纯文字外观；选择类子模式逐项配图标，
    // 与参考图 LibreCAD Select 菜单"每项一带图标"的外观一致。
    // 创建带下拉菜单的工具按钮（直线/圆形共用同一套创建逻辑，消除重复代码）。
    // 主按钮触发 mainToolId，下拉菜单包含 subModes 中的每一项。
    void createDropdownTool(QToolBar* tb, QActionGroup* group, QList<QAction*>& bucket,
                            const QString& icon, const QString& btnText,
                            const QString& mainToolId, const QString& mainTip,
                            const QString& shortcut, const QString& menuTitle,
                            const QVector<ToolSubMode>& subModes);
    // 直线 / 圆形子模式定义的唯一数据源（工具条与菜单共用）
    static const QVector<ToolSubMode>& lineSubModes();
    static const QVector<ToolSubMode>& xlineSubModes();   // 构造线（Xline）子模式唯一数据源
    static const QVector<ToolSubMode>& circleSubModes();
    static const QVector<ToolSubMode>& arcSubModes();    // 圆弧子模式唯一数据源
    static const QVector<ToolSubMode>& polySubModes();   // 多边形子模式唯一数据源
    static const QVector<ToolSubMode>& splineSubModes();  // 样条绘制子模式（含自由手绘）唯一数据源
    static const QVector<ToolSubMode>& splineEditSubModes(); // 样条编辑命令唯一数据源
    static const QVector<ToolSubMode>& ellipseSubModes();   // 椭圆绘制子模式唯一数据源
    static const QVector<ToolSubMode>& polylineSubModes();  // 折线绘制+9 个编辑唯一数据源
    static const QVector<ToolSubMode>& selectSubModes();    // 选择菜单 8 项唯一数据源
    void buildEllipseMenu(QMenu* m);         // 【椭圆】菜单：与附图 FreeCAD Ellipse 菜单逐项一致
    void buildPolylineMenu(QMenu* m);        // 【折线】菜单：与附图 FreeCAD Polyline 菜单 10 项逐项一致
    void buildDocks();
    void connectSignals();
    // 右栏垂直布局：按「当前可见的右栏 dock」重新分配高度。
    // dock 显隐（关闭合规检查面板、隐藏约束栏等）时自动重算，
    // 避免固定比例分配导致某个面板被压扁、底部控件溢出视口。
    void applyRightDockLayout();

    // ---- 界面定制（CUIx + 命令别名，二次开发生态）----
    void initCui();                          // 注册内置 UI、载入默认别名/CUIx、首次应用
    void runToken(const QString& cmd);       // 自定义工具条按钮派发：工具→setActiveTool，否则 execute
    void applyCui();                         // 重建自定义工具条 + 应用当前工作空间可见性
    void rebuildCustomToolbars();            // 依据 CuiManager 重建自定义工具条（整体替换）
    void applyWorkspaceVisibility();         // 依据当前工作空间 show/hide 工具条与菜单
    void openAliasFile();                    // 打开/创建默认 .pgp（系统编辑器）
    void newToolbarDialog();                 // 新建自定义工具条对话框
    void saveCurrentAsWorkspaceDialog();     // 以当前可见 UI 保存为工作空间

    // 窗口显示时按其所在屏幕的可用区域（排除任务栏/系统栏）校正几何：
    // 宽/高不超过可用区域、整体居中于可用区域，确保任意常见分辨率下完整可见、
    // 左右边缘均不超出屏幕。构造函数里先给一个合理的默认几何，showEvent 中
    // 在真实屏幕上下文中再校正一次（避免窗口管理器首次 show 覆盖程序设定的位置）。
    void ensureVisibleOnScreen();
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    // 跨屏幕/窗口尺寸阈值时统一重排工具条、参数条与停靠面板比例。
    // 只在密度档位变化时生效，避免 resize 递归与用户手动调整被反复覆盖。
    void applyResponsiveLayout();
    int lastLayoutDensity_ = -1; // 上次应用的 ui::UiMetrics::Density，-1=尚未应用
    bool firstShow_ = true;     // 仅在首次 show 时校正几何，避免干扰用户后续的手动缩放/移动

    void saveFile();
    void openFile();

    // ---- 数据库绘图存储 ----
    // 启动时尝试连接；失败不报错、不中断（静默降级到纯文件存储），仅状态栏回显。
    void initDatabase();
    // 状态栏刷新连接状态文本（已连接 / 未连接（使用文件））
    void updateDbStatus();
    // 打开「数据库绘图记录」对话框（表格 + 操作列 + 保存/另存模板）
    void onShowDbDrawings();
    // 打开「数据库配置」对话框（编辑连接信息并保存到本地配置文件）
    void onShowDbConfig();
    // 配置对话框「确定」回传：应用连接信息 + 写配置文件 + 重连 + 刷新状态
    void onDbConfigApplied();
    void onDbConfigAccepted(const QString& driver, const QString& dbPath,
                            const QString& host, const QString& dbName,
                            const QString& user, const QString& pass, int port);
    // 当前图纸 -> drawings 表（JSON 文本）
    void saveCurrentToDatabase(const QString& name);
    // 当前图纸 -> templates 表（JSON 文本 + 当前图纸尺寸作为参考尺寸）
    void saveCurrentAsTemplate(const QString& name);
    // drawings 表按 id 取回 JSON -> 临时文件 -> readDrawing（复用既有打开/渲染逻辑，零重复）
    void openDrawingFromDb(int id);
    // templates 表按 id 取回 JSON + 参考尺寸 -> readDrawing -> 按用户新尺寸 setScaleRatio（同形异尺寸）
    void applyTemplateFromDb(int id);
    // 兼容旧调用名：纯转发到 openDocFromJsonBytes，不再写临时文件、不再走 readDrawing。
    // 解析/重建语义由 SketchModel::applyDrawingJson 单一承载。
    bool loadDrawingJsonViaTempFile(const QString& json, QString* errOut);
    // GUI 外壳：新建文档标签 + 读后刷新；模型重建一行转发给 core API。
    bool openDocFromJsonBytes(const QByteArray& bytes, QString* errOut);

    // ---- 启动页：启动=继续上次工作 ----
    // 恢复项优先（P0-02 快照），其次 新建（空白 / A0~A4 模板+标题栏样式）/ 打开最近 / 打开其他。
    // 对话框只做选择不动模型；执行统一在 exec 返回后分派（与 CrashRecoveryDialog 同设计）。
    void showStartupPage();
    // 模板化新建的唯一入口：启动页模板按钮共用同一 new drawing 流
    //（applyNewDrawing 原样）；TitleBlockStyle::None 时在同一撤销步内静默移除标题栏层。
    void createTemplatedDrawing(const SheetSpec& spec, double ratio, TitleBlockStyle tb);
    // 空白新建唯一入口：菜单「新建」（Ctrl+N）直接给空白图面（标准图层 + A4 横向
    // 1:1 规格基准，无图框/标题栏图元，零弹窗）；幅面与图框走【新建图框】。
    void createBlankDrawing();
    // 【图纸】>【新建图框】：弹窗收集图框选项 → 新文档生成；applySheetFrame 为纯落盘封装
    void openSheetFrameDialog();
    void applySheetFrame(const SheetFrameOptions& opts, double scaleRatio);
    // 「无标题栏」样式：移除标题栏层全部图元（Quiet，并入「新建图纸」同一撤销步）
    void removeTitleBlockElements();
    // 启动页打开首图：成功后若「出厂空白图」仍在（唯一/未命名/不脏/无图元）则收走它，
    // 避免留下一个永远不会用的空标签；失败回滚后窗口仍保持一张可用空白图。
    int  openDocAdoptingBlank(const QString& path);
    // 唯一文档是否为「出厂空白」：未命名 + 不脏 + 无图元
    bool isPristineBlank(const DocSession* s) const;
    // 收走 0 号位的出厂空白文档（视图先于会话析构；活动下标自动收缩）
    void closePristineFirstDoc();

    // ---- 多文档标签（DocTab）----
    // 每文档一份模型/视图/撤销栈/命令行历史/脏标记；标签显示文件名 + "*" 未保存。
    void buildDocArea();                    // 标签条 + 页栈 + 首页（中央部件在此组装）
    DocPage makeDocPage(DocSession* d);     // 为会话创建一页（视图 + 标尺十字），登记入页栈
    void hookActiveDoc();                   // 活动文档接线：断开旧连接 → 重绑全部消费者 → 状态回显
    void switchToDoc(int idx, bool forceHook = false);  // 切换活动文档（互换命令行历史/重绑/回显）
    QString docTabText(int idx) const;      // 标签文本 = title()（含 "*" 脏标记）
    void syncTabTitle(int idx);             // 刷新单个标签文本
    bool confirmCloseDoc(int idx);          // 脏文档关闭保护：保存 / 不保存 / 取消
    void closeDocAt(int idx);               // 关闭文档：销毁页面+会话；全关后回落到空白图
    int  openDocInteractive(const QString& path);   // 新标签打开图纸；失败回滚返回 -1
    // ---- 崩溃不丢稿：自动保存 / 恢复 / 设置 ----
    void setupAutoSave();                       // 构建 autoSave_/appSettings_，接信号，启动定时器
    void offerCrashRecovery();                  // 启动扫描 .sv$ → 有残留则弹恢复对话框
    void openAutoSaveOptions();                 // 自动保存设置对话框（间隔/次数/磁盘阈值）
    void onAutoSaveRecovered(const AutoSave::Snapshot& s);  // 执行恢复
    void onAutoSaveDiscarded(const AutoSave::Snapshot& s);  // 丢弃单份
    void onAutoSaveDiscardAll();                // 丢弃全部
    void closeEvent(QCloseEvent* e) override;   // 正常退出：停定时器 + 清理 .tmp 残留

    // ---- 应用级配置持久化（AppSettings + 选项对话框）----
    // 崩溃不丢稿专用入口打开在先；其余键的读/写全部走这里，保证只有一条通道。
    void loadAppSettingsOnStartup();            // 启动载入：几何/布局/显示开关/最近文件（读注册表，不阻塞）
    void applySettingLive(const QString& key, const QVariant& v);   // settingChanged 统一消费点（含取消回滚）
    void saveAppSettingsOnClose();              // 关闭保存：几何/布局/显示开关/打印设置 + 写失败提示
    void openOptionsDialog();                   // 工具 → 选项...
    // AI 自然语言助手：appSettings_ 就绪后构建编排层 + 后端 + 上下文采集并接线；
    // applyAiSettings 在选项变更（settingChanged 命中 ai/ 键）时热更新后端参数/类型。
    void initAiAssistant();
    void applyAiSettings();
    // DWG 转换组件缺失指引（意图 D③）：版本串原文 + 「未安装 DWG 转换组件」+ 帮助链接。
    // isRead=true 为打开场景（ver/humanVer 为文件版本串与可读名）；false 为另存场景。
    void warnDwgConverterMissing(bool isRead, const QString& ver, const QString& humanVer);
    // 最近文件（files/recentEntries 消费方；MRU 语义在 core/RecentFiles）
    void pushRecentFile(const QString& path);   // 成功读档/存盘后登记（去重置顶、按上限截断）
    void rebuildRecentMenu();                   // 重建「最近打开」子菜单（缺失项灰显/右键固定删除）
    QString rememberDialogDir() const;          // 文件对话框起始目录：默认存盘目录 > 上次目录 > 系统
    void exportDxf();
    // P0-01：弹出版本下拉（R12 / R2000，默认 R12），供「导出 DXF」与「另存为 DXF」共用
    cadfmt::DxfVersion chooseDxfVersion();
    void changeDrawingScale();      // 修改绘图比例（图形:实际），并按比例缩放已有图元
    void syncTitleBlockScale();     // 把当前比例写进标题栏「比例」栏（tb:field:scale）
    void insertStandardTitleBlock(); // 插入标准标题栏：选文件→取元数据→在图框外追加标题栏（不改动已有图元）
    void generateFramedTitleBlock(); // 按幅面自动套框：选幅面→算内容包围盒→buildAutoFrameTitleBlock→只追加（不改动已有图元，标题栏自动避让）

    // 阵列复制：基于当前选择集生成矩形 / 环形阵列副本（原图元保留，副本继承全部属性）
    void arrayRectangular();   // 矩形阵列...：打开 ArrayDialog(矩形页) → makeRectangularArray
    void arrayPolar();         // 环形阵列...：打开 ArrayDialog(环形页) → makePolarArray（非模态，支持视图拾取中心）
    void arrayPath();          // 路径阵列...：沿选区中第一条 Polyline/Spline 等距布点 → makePathArray
    void onCanvasPointPicked(const Vec3& p);   // 视图拾取中心点完成后回填对话框并复位拾取态

    // 连合（JOIN）：把选中的同层 Line/Arc 按端点容差连合为 Polyline（GUI 传真实 snap 容差）
    void joinSelected();

    // ---- 剪贴板族（copyclip / copybase / pasteclip / pasteblock GUI 入口）----
    void copyClipToClipboard(bool withBase);   // withBase=false: 包围盒左下角为基点；true: 进入基点拾取
    void pasteFromClipboard(bool asBlock);     // asBlock=false: 平移粘贴；true: 转为块引用插入
    void handleClipPick(const Vec3& p);        // onCanvasPointPicked 的剪贴板拦截分支
    void finishClipPick();                     // 复位剪贴板拾取态与光标

    // 镜像（点 / 线）：选中图元 → 点「镜像」→ 选基准（点 / 直线）→ 自动生成镜像副本
    void mirror();                          // 入口：弹出"点镜像 / 线镜像"选择
    void handleMirrorPick(const Vec3& p);   // 拾取回调：收集基准（点 / 线的两点）并执行
    void applyMirror(bool isPoint, const Vec3& b1, const Vec3& b2);  // 生成镜像副本并写回模型
    void finishMirror();                    // 复位镜像交互状态与光标
    void onPointPickCancelled();            // 拾取阶段 Esc/右键取消

    // 剖面填充（GB/T 4457.5-2013）：进入「区域选择模式」——按鼠标点击位置自动识别
    // 该点所在的封闭区域并只填充它（相邻区域不受影响，嵌套闭环自动作内孔掏空）。
    void sectionFill();
    // 剖面填充参数：对**已填充的剖面区域（选中的 Hatch 图元）**就地重设材料类别/角度/间距，
    // 随时把「通用金属」换成「砖墙/石材/木材」等工程图案；无选中时仅更新默认样式。
    void sectionFillParams();
    void sectionFillSelected();                            // 用选中的边界/闭合图元填充（跳过自动追踪）
    void openRegionManager();                             // 边界区域(REGION)管理对话框
    void openCleanup();                                   // 图形清理（PURGE+OVERKILL）对话框
    void openInquiry();                                 // 测量查询面板入口（菜单 + 工具条共用）
    void openMTextDialog();                             // MTEXT 多行文字：新建/编辑入口
    void openStyleManager();                            // STYLE 文字样式管理器：创建/修改/删除/批量应用
    void editElementText(int id);                       // 双击 Text/MText/Table 进入编辑
    void openGroupManager();                            // GROUP 编组管理器（创建/加入/移除/整体选中）
    void openQSelect();                                 // QSELECT 快速选择（按类型/属性筛选落地选择集）
    void openFilterDialog();                            // FILTER 过滤器（多条件组合 + 保存复用）
    void openUnitsLimits();                             // UNITS/LIMITS 单位与图纸界限设置面板
    void openSnapSettings();                            // OSNAP 捕捉设置面板（全局持久配置）

    // ---- 脚本宿主（二次开发）----
    void onRunJavaScript();                             // 弹窗输入 JS 源码并执行
    void onRunScriptFile();                              // 选择脚本文件按扩展名执行

    // ---- 插件框架（原生 SDK 二次开发）----
    void onLoadPlugin();                                // 选择插件文件并加载
    void onReloadPlugins();                             // 重新加载插件目录
    void refreshPluginMenu();                           // 刷新「已加载插件」子菜单

    // ---- 打印 / 出图模块 ----
    void openPrintSettings();                            // 打印设置（页面 + CTB 样式 + 视口）
    void openPrintPreview();                             // 打印预览（QPrintPreviewWidget）
    void printDirect();                                 // 直接打印到打印机（模型空间）
    void exportPdfDirect();                             // 直接导出 PDF（QPdfWriter）
    void exportPdfLayoutsDirect();                      // 按布局表导出 PDF（每布局一页；空表回落模型空间单页）
    void openPublish();                                 // 发布（PUBLISH）：勾选布局批量出图
    // 把活动图纸的幅面规格同步到「当前打印设置」的纸张与方向（只动这两个字段）。
    // 修复「新建 A4 横向 → 打印预览/导出 PDF 却出 A4 纵向」：页面设置必须从图纸
    // 幅面派生。调用点 = 新建图纸落幅面后 / 读档成功后 / 切换活动文档后，
    // 保证多文档下也始终跟随当前图纸创建时选择的幅面与方向。
    void syncPrintSettingsToSheet();
    // ---- 区域拾取模式的响应（由 GraphicsView 的信号驱动）----
    void onRegionPickRequested(double x, double y);   // 左键点选：识别→填充该点所在封闭区域
    void onRegionHover(double x, double y);           // 光标移动：实时高亮"将要填充的区域"
    void onRegionPickCancelled();                     // Esc / 右键 / 切换工具 → 退出拾取模式
    void onRegionPickParams();                        // Enter → 打开剖面参数对话框
    void exitRegionPick(const QString& logMsg);       // 统一退出拾取模式（复位光标与高亮）
    void refreshPickLoopSet();                        // 惰性重建全图闭环集合缓存

    // ---- 块（Block）GUI 入口 ----
    // 把命令行 block create/insert/redefine/explode/delete/rename 封装为可视化操作。
    // 两个菜单（【编辑>修改>块】与【绘图>块】）共用同一个 buildBlockMenu 填充，
    // 保证两处入口完全一致。
    void buildBlockMenu(QMenu* m);                    // 填充一个「块(&B)」子菜单
    void openInsertBlockDialog();                     // 插入块...（带预览）
    void openCreateBlockDialog();                     // 创建块...
    void openBlockManagerDialog();                    // 块管理器...（重命名/删除/重定义）
    void openBlockEditorDialog();                     // BEDIT 在位编辑块（改一份定义 → 全部引用同步）
    void openBlockEditorDialog(const QString& blockName);   // 指定块名直接打开（双击块引用入口）
    void openDesignCenter();                          // 设计中心（符号库浏览/插入）侧栏
    void explodeBlockFromMenu();                      // 分解块...（当前选中的块引用）
    void openAttachXrefDialog();                      // 附加外部参照...（选择文件 + 路径类型）
    void detachXrefFromMenu();                        // 分离外部参照...（从已附加列表中选择）
    void insertBlockAtViewCenter(const QString& name); // 设计中心双击块 → 视图中心插入引用
    void openStdPartTemplateLibrary();                // 标准件原图模板库侧栏
    void insertStdPartTemplate();                     // 按面板定位设置插入标准件
    void saveStdPartTemplateDrawing(const QString& path); // 面板预览图元保存为图纸
    void saveStdPartInstanceJson(const QString& path);    // 保存参数实例 JSON
    void openStdPartInstanceJson();                       // 打开参数实例 JSON 并重新渲染插入
    void insertStdPartInstanceIntoDrawing(const SketchCAD::StdPartInstance& inst);

    // 由模板 id + 参数 + 定位组装可保存/可重放的标准件实例
    SketchCAD::StdPartInstance makeStdPartInstance(const QString& templateId,
                                                   const QVariantMap& params,
                                                   const SketchCAD::StdPartPlacement& placement,
                                                   QString* err) const;

    // ---- 样式（线宽 / 颜色）----
    void applyWidth(double px);               // 设默认线宽；若有选中则同时改选中图元
    void applyLineStyle(int idx);             // 设默认线型；若有选中则同时改选中图元
    void applyColor(const QColor& c);         // 设默认颜色；若有选中则同时改选中图元
    void pickCustomColor();
    void syncStyleWidgets(const QColor& c, double px);   // 模型 -> 各控件回显
    void syncLineStyleWidgets(int styleIdx);              // 线型 -> 各下拉框回显

    static const QVector<QPair<QString, QColor>>& presetColors();

    static QJsonObject elementToJson(const Element& e);
    static Element elementFromJson(const QJsonObject& o);

// ---- 菜单构建辅助（DRY：统一 build*Menu 中的重复子菜单 / 分组布局逻辑）----
    // 生成一个"带图标的二级子菜单"，并把 ids 中已注册的动作逐个加入。
    void addSubMenu(QMenu* parent, const QString& iconId,
                    const QString& title, const QStringList& ids);
    // 把若干组动作以"分隔线分组"扁平排入菜单（用于样条/椭圆/折线等菜单布局）。
    void addFlatGroups(QMenu* parent,
                       const std::initializer_list<QStringList>& groups);

public:
    // ---- 无对话框的可测接缝 ----
    // 上面的新建/打开/保存都靠模态对话框取参数，离屏测试无法驱动，导致这层胶水
    // 长期零覆盖（曾在一次重构中把 saveFile 的写盘段落误删，没有任何测试变红）。
    // 这里把「参数已经确定之后」那一段抽出来，测试即可跑完整往返：
    //   新建 → 改比例 → 存成 JSON/DXF/STEP/DWG → 再读回来 → 比对。
    SketchModel* model() const { return model_; }
    GraphicsView* view() const { return view_; }   // 供测试断言"打开后是否真的看得见图"
    // 多文档可测接缝：会话表（纯逻辑层）——开多张图/独立撤销/脏标记/跨文档剪贴板均可直测
    DocManager* docManager() const { return docs_; }
    void applyNewDrawing(const SheetSpec& spec, double scaleRatio);
    bool writeDrawing(const QString& path, QString* err = nullptr);   // 按扩展名选格式
    bool readDrawing(const QString& path, QString* err = nullptr);

    // 启动对话框流：启动页 → 首启动隐私明示 → 上次异常退出提示。
    // 必须由 main() 在「主窗口 show() 且 splash 已销毁」之后触发——若在构造期以
    // singleShot(0) 注册，回调会在 splash 停留等待的 wait.exec() 嵌套事件循环里
    // 抢跑弹出模态对话框，被置顶 splash 完全遮挡（表现为"卡在启动画面"假死）。
    void runStartupDialogFlow();
    // ---- P0-04 大图纸打开 ----
    // 大文件后台解析开关（> kAsyncLoadBytes 走线程池 + 模态进度对话框）。
    // 自测置 false 走纯同步路径（离屏环境无交互，模态对话框会阻塞）。
    static bool s_asyncLoadEnabled;
    // 带内存防护的实现：任何大批量分配 std::bad_alloc → 「弹窗 + 日志 + 保持程序可用」，
    // 绝不 terminate。readDrawingImpl 是原同步实现；modelTouched 标记模型是否已被
    // clear（决定 catch 时是否需要恢复到已知空态）。
    bool readDrawingImpl(const QString& path, QString* err, bool* modelTouched);
    double lastOpenMs_ = 0;   // P0-04：最近一次成功打开的耗时（ms；状态栏数据面板）
    // 所有「非即时工具」子模式的工具 ID 汇总（去重）——UI 一致性测试的接缝：
    // 每个 UI 入口（下拉/菜单）的 id 都必须在 ToolRegistry 里有对应工具实现，
    // 否则 setActiveTool(id) 会静默失效（命令点了没反应）。
    // instant 项（全选/反选等）直接调用 model_，不依赖注册表，故不纳入。
    static QStringList allSubModeToolIds();
};
} // namespace SketchCAD
