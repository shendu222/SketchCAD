#pragma once
#include <QString>
#include <QStringList>
#include <QMap>
#include <QVector>
#include <memory>
#include <functional>
#include <utility>
#include <vector>
#include "Vec.h"
#include "Element.h"
#include "ElementFactory.h"

namespace SketchCAD {

class SketchModel;
class CommandInterpreter;   // 前向声明（须在命名空间内，否则签名退化为全局类型）

// ============================================================
// 命令模式基础设施：ICommand 接口 + CommandContext + CommandRegistry
// ============================================================

/// 所有命令共享的执行上下文。把原来 if-else 链中反复定义的
/// parsePts / parseRefs / makeLine lambda 收敛为成员方法（DRY）。
struct CommandContext {
    SketchModel* model;          ///< 数据模型（addElement / log / element …）
    const QStringList& toks;     ///< 已分词的命令行输入
    const QString& cmd;          ///< 命令名（toks[0].toLower()）
    CommandInterpreter* interp = nullptr; ///< 所属解释器（宏/脚本命令回放用）

    // ---- 公共解析工具（消除重复 lambda） ----
    bool parsePoint(int idx, Vec3& out) const;             ///< 解析 toks[idx] 为 Vec3（UCS 感知：数字坐标按当前 UCS 解释）
    std::vector<Vec3> parsePts(int start, int n) const;    ///< 从 start 连续解析 n 个点（UCS 感知）
    std::vector<int>  parseRefs(int start, int n) const;   ///< 从 start 连续解析 n 个图元 ID
    void makeLine(const Vec3& a, const Vec3& b) const;     ///< 创建直线并记录日志
    // 字符串 → Vec3，随后经 model->toWorld 换算到世界系（与 CommandLine 分段式
    // parsePointToWorld 的绝对坐标语义同源：数字坐标一律按当前 UCS 解释，
    // 默认世界系下为恒等变换）。位移/长度/角度类参数不走此入口（用 toDouble 直解）。
    bool tryParsePoint(const QString& s, Vec3& out) const;
    // 纯解析（不换算）：字符串 → Vec3，仅供确需原始数值的场合（如自测回归锚点）
    static bool tryParsePointRaw(const QString& s, Vec3& out);
};

/// 命令接口（Command Pattern）
class ICommand {
public:
    virtual ~ICommand() = default;
    virtual bool execute(const CommandContext& ctx) = 0;
};

/// Lambda 包装器：用于 undo / redo / clear 等一行命令，
/// 避免为每个一行命令单独建类。
class LambdaCommand : public ICommand {
    std::function<bool(const CommandContext&)> fn_;
public:
    explicit LambdaCommand(std::function<bool(const CommandContext&)> fn)
        : fn_(std::move(fn)) {}
    bool execute(const CommandContext& ctx) override { return fn_(ctx); }
};

/// 命令注册表（Factory + Singleton）。
/// 启动时自动注册所有内置命令；CommandInterpreter::execute()
/// 只需查找并分派，不再有 if-else 链。
/// 支持精确匹配（绝大多数命令）和前缀匹配（line_* 系列）。
class CommandRegistry {
public:
    static CommandRegistry& instance();

    void registerExact(const QString& name, std::shared_ptr<ICommand> cmd);
    void registerPrefix(const QString& prefix, std::shared_ptr<ICommand> cmd);

    ICommand* findExact(const QString& name) const;
    ICommand* findPrefixMatch(const QString& name) const;
    QStringList exactNames() const;

private:
    CommandRegistry();                 ///< 构造时注册全部内置命令
    void registerBuiltins();

    QMap<QString, std::shared_ptr<ICommand>> exact_;
    QVector<QPair<QString, std::shared_ptr<ICommand>>> prefixes_;
};

// ============================================================
// 具体命令声明
// ============================================================

// ---- 基础绘图 ----
class LineCommand    : public ICommand { public: bool execute(const CommandContext&) override; };
class CircleCommand  : public ICommand { public: bool execute(const CommandContext&) override; };
class Circle3PCommand: public ICommand { public: bool execute(const CommandContext&) override; };
class ArcCommand     : public ICommand { public: bool execute(const CommandContext&) override; };
class RectCommand    : public ICommand { public: bool execute(const CommandContext&) override; };

/// poly / spline 逻辑相同，仅类型和名称不同 —— 构造时注入。
class PolySplineCommand : public ICommand {
    ElementType type_;
    QString name_;
public:
    PolySplineCommand(ElementType t, const QString& name) : type_(t), name_(name) {}
    bool execute(const CommandContext&) override;
};

// ---- 直线子模式（line_* 前缀家族） ----
class LineModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 构造线（Xline）：精确 "xline" + 前缀 "xline_" 家族 ----
// 无限直线 = 通过点 + 方向角；复用 line:: 几何计算，结果线段转无限直线。
//   xline x,y <角度> | xline x1,y1 x2,y2   两点/过点+角度（默认方式）
//   xline_h x,y / xline_v x,y              水平 / 竖直过点
//   xline_angle x,y [角度]                  指定角度（缺省 30°）
//   xline_bisector refId1 refId2 x,y        两直线角平分线
//   xline_parallel refId x,y                平行于参考直线过点
class XlineCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 圆弧子模式（arc_* 前缀家族）----
class ArcModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 多边形子模式（poly_* / rect_chamfer / rect_fillet 前缀家族）----
class PolyModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// 样条子模式命令（spline_parabola / spline_hyperbola）
class SplineModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 椭圆子模式（ellipse_* 前缀家族）----
// 与 UI 共用 ellipse::compute；命令行没有真实光标，故把最后一个点当作光标位置。
class EllipseModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 折线族：精确 "polyline" + 前缀 "polyline_" 9 个编辑命令 ----
// 全部走同一个 PolylineModeCommand，按 ctx.toks[0] 分派到具体实现。
class PolylineModeCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 编辑 ----
class DeleteCommand : public ICommand { public: bool execute(const CommandContext&) override; };
class TrimCommand   : public ICommand { public: bool execute(const CommandContext&) override; };
class ListCommand   : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 查询测量（Inquiry；几何实现在 Inquiry.{h,cpp}）----
class DistCommand    : public ICommand { public: bool execute(const CommandContext&) override; };  // dist x1,y1 x2,y2
class AreaCommand    : public ICommand { public: bool execute(const CommandContext&) override; };  // area <id>|x,y...
class MassPropCommand: public ICommand { public: bool execute(const CommandContext&) override; };  // massprop [id...]
class IdCommand      : public ICommand { public: bool execute(const CommandContext&) override; };  // id x,y

// ---- 修改菜单（Modify）-- 单一 ModifyCommand 按 ctx.cmd 分派所有 modify_* 子命令
//  覆盖：move, copy, duplicate, rotate, scale, mirror, revert, lengthen,
//        offset, break_at, divide, fillet, bevel, explode, align, stretch,
//        plus "delete <id>" 作为保留的精确命令（已有 DeleteCommand 接管）
// ------------------------------------------------------------
class ModifyCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 视图 ----
class PlaneCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 用户坐标系（UCS）----
// 单一类按 ctx.toks[1] 分派（与 PlaneCommand 同层）：
//   ucs                     显示当前 UCS 与用法
//   ucs world | w           切回世界坐标系
//   ucs view                对齐视图（平面视图下视图系=世界系）
//   ucs 3p <p1> <p2> [p3]   三点定义：原点 p1、X 正向 p1→p2（p3 兼容占位）
//   ucs object <id>         对象定义：取图元前两点（原点 + X 正向）
//   ucs z <x,y> <角°>       Z 轴定义：原点 + 绕世界 Z 旋转角
//   ucs origin <x,y> [角°]  平移原点（可选旋转）
//   ucs save <名>           当前 UCS 存为命名
//   ucs set|restore <名>    切换到命名 UCS
//   ucs delete <名>         删除命名 UCS（WORLD 不可删）
//   ucs list | ?            列出命名 UCS 与当前 UCS
//   ucs coords wcs|ucs      坐标读数显示模式切换（世界/用户）
//   ucs <名>                直接切换到已存在的命名 UCS（便捷形式）
class UcsCommand : public ICommand { public: bool execute(const CommandContext&) override; };
class GridCommand  : public ICommand { public: bool execute(const CommandContext&) override; };
class ZoomCommand  : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 样式 ----
class WidthCommand : public ICommand { public: bool execute(const CommandContext&) override; };
class ColorCommand : public ICommand { public: bool execute(const CommandContext&) override; };
class ChainCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 标注 / 约束 ----
class DimCommand       : public ICommand { public: bool execute(const CommandContext&) override; };
class DimSmartCommand  : public ICommand { public: bool execute(const CommandContext&) override; };
class ConstraintCommand: public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 约束自动生成（几何关系「自动计算 + 生成」）----
// 与 ConstraintSolver::drawPerpendicularTo / commonTangents / quadrantConnector 对接：
//   perp <lineId> <x,y>               过 (x,y) 作直线垂直于指定直线
//   tangent2 <circleIdA> <circleIdB>  求两圆/弧的全部公切线（外+内，0..4 条）
//   qconnect <targetId> <x,y>         从 (x,y) 连到目标圆/弧最近的象限点
class PerpCommand      : public ICommand { public: bool execute(const CommandContext&) override; };
class Tangent2Command  : public ICommand { public: bool execute(const CommandContext&) override; };
class QConnectCommand  : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 选择（对应选择菜单 / FreeCAD Sketcher 选择命令）----
// 同一类按 ctx.cmd 分派：select_all / select_none / invert /
// select_entity <id> / deselect_entity <id> / select_contour <id> /
// select_intersected <id> / deselect_intersected <id> /
// select_layer <name> / deselect_layer <name>
class SelectCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 快速选择（QSELECT）：按 图元类型 / 图层 / 颜色 / 线型 四维过滤并选中匹配图元 ----
// 交互模式（GUI）由 MainWindow 直接打开 QSelectDialog；本命令提供无头 / 脚本等价入口，
// 单行关键字形式：qselect type=直线 layer=0 color=#ff0000 linestyle=实线
// （任一维省略 = 不过滤该维；全空 = 不执行选择仅提示，避免盲目全选）。
class QSelectCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 图层管理 ----
// 按 ctx.cmd 分派（layer 为顶层精确命令）：
//   layer add <名称> [颜色] [线宽] [线型]
//   layer delete <名称> / rename <旧名> <新名>
//   layer visible <名称> [on|off]   layer lock <名称> [on|off]
//   layer set <名称> <color|width|style> <值>
//   layer assign <名称>   （把选中图元移入该层）
//   layer apply  <名称>   （把图层样式套用到本层图元，批量改属性）
//   layer list
// 所有"改属性/显示控制"都只作用于本层图元，其他图层不受影响。
class LayerCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 块（Block）命令族 ----
// 单一类按 ctx.cmd 分派（与 ModifyCommand / SelectCommand 同构）：
//   block create <块名> [基点x,y] [delete|keep]  从当前选择集创建块定义（delete=用引用替换原图元）
//   block insert <块名> <x,y> [旋转] [sx] [sy]   插入块引用
//   block list                                    列出所有块定义
//   block info <块名>                             打印块定义详情（图元数/属性/动态参数）
//   block redefine <块名>                         用当前选择集重定义块（所有引用同步）
//   block explode <引用id>                        把块引用分解为独立图元
//   block delete <块名> / block rename <旧名> <新名>
//   attdef  <块名> <标签> [提示] [x,y] [字高]      为块定义追加属性定义（属性块）
//   attedit <引用id> <标签> <值>                   编辑块引用的属性值
//   attlist [引用id]                               属性提取：无 id 时列出全部引用的属性
//   dynset  <引用id> <参数名> <值|状态名>          设置动态参数（数值或可见性状态）
//   dynlist <块名>                                 列出块定义的动态参数
class BlockCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 剪贴板族（copyclip / copybase / pasteclip / pasteblock）----
// 单一类按 ctx.cmd 分派（与 BlockCommand / ModifyCommand 同构）：
//   copyclip                 把当前选择集写入内部剪贴板（基点 = 选区包围盒左下角）
//   copybase <x,y>           同上，但基点用户指定（AutoCAD COPYBASE 语义）
//   pasteclip [x,y]          粘贴为独立图元：基点对齐落点（缺省 0,0；GUI 菜单进入光标拾取）
//   pasteblock <x,y>         粘贴为块：整包收进块定义 + 放置一个块引用
// 剪贴板数据 = 版本化 JSON（自定义 mime），旧版/损坏内容一律拒绝并提示，不崩溃。
class ClipCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 外部参照（Xref）命令族 ----
// 按 ctx.cmd 分派（与 LayerCommand / BlockCommand 同构），语义对齐 AutoCAD 的 XATTACH/XDETACH：
//   xref attach <文件路径> [full|relative|none] [x,y] [旋转] [sx] [sy]
//                                  附加外部参照：路径类型默认 full；插入点默认 (0,0)、
//                                  缩放默认 1.0、旋转默认 0°
//   xref detach <块名>             分离外部参照：删除该 Xref 定义及其全部参照实例
//   xref list                      列出本图直接附加的外部参照（含路径与状态）
//   xref path <块名>               打印该外部参照解析后的绝对路径（诊断用）
class XrefCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 帮助 ----
class HelpCommand : public ICommand { public: bool execute(const CommandContext&) override; };

// ---- 命令别名（acad.pgp 兼容）与界面定制（CUIx）命令注册 ----
// 同样收注册表引用，避免 registerBuiltins() 静态初始化器内再入 instance()（magic statics）。
class CommandRegistry;
void registerAliasCommands(CommandRegistry& reg);
void registerCuiCommands(CommandRegistry& reg);

// ---- P3D-09：v2v3d 命令族（方案 12.9 步 4 追加式——export/check/convert）----
// 声明独立 V2V3dCommands.h（实现自足——D46 计划生成 core 层同词表）；此处前置声明
// 供 registerBuiltins 调用（Commands.cpp include V2V3dCommands.h 取完整声明）。
void registerV2v3dCommands(CommandRegistry& reg);

} // namespace SketchCAD
