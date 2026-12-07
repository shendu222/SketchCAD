#pragma once
#include <QWidget>
#include <QColor>

class QLabel;
class QLineEdit;
class QDoubleSpinBox;
class QSpinBox;
class QPushButton;
class QComboBox;
class QCheckBox;
class QFormLayout;
class QWidget;

namespace SketchCAD {
class SketchModel;

// 标签列可收缩时的文本设置：全文存 _fullText，显示态按可用宽度省略。
void setElidedLabel(QLabel* lb, const QString& text);

// 右侧上方属性面板：动态显示选中图元属性，支持编辑与实时更新
class PropertyPanel : public QWidget {
    Q_OBJECT
public:
    explicit PropertyPanel(SketchModel* m, QWidget* parent = nullptr);
    // 多文档切换重绑：换绑活动文档，清掉旧文档的选中 id 并按新模型重建
    void setModel(SketchModel* m) { model_ = m; curId_ = -1; onModelChanged(); }
    void load(int id);
    // 语言切换：重译表单静态标签（编号/类型/名称/图层/几何/文字等行标签）。
    // 动态字段值（坐标/名称/文本）由 load()/onSelectionChanged 下次刷新时重算。
    void retranslate();
public slots:
    void onSelectionChanged(int id);
    void onModelChanged();
    // 默认样式变化：当前未选中图元时同步清空为新的默认值。原为构造函数的自接 lambda，
    // 后因信号接线收口到 ModelMediator 而抽成 public slot，由中介者统一订阅。
    void onDefaultStyleChanged(const QColor& color, double width);
    void onDefaultLineStyleChanged(int style);
private:
    SketchModel* model_;
    int curId_ = -1;
    bool updating_ = false;
    // 标签列可收缩：宽度变化时按新宽度重算省略号（全文存 _fullText）。
    bool eventFilter(QObject* obj, QEvent* ev) override;
    QFormLayout* form_ = nullptr;
    QLabel *lId, *lType;
    QLineEdit *eName, *eLayer, *eText;
    // 几何：起点(x,y)、终点(x,y)、长度、夹角、半径
    QDoubleSpinBox *sX, *sY, *sX2, *sY2, *sLen, *sAng, *sR;
    QLabel *labX, *labY;               // 「起点 X/Y」在非直线图元上要改叫「基点 X/Y」
    QDoubleSpinBox *sDimValue;          // 标注尺寸值（可编辑，驱动源图元几何）
    // ---- 文字图元通用属性（字体/字号/宽度因子/对齐，需求 C：属性面板可编辑文字样式）----
    QComboBox *cTextStyle;              // 文字样式（字体）：取自模型 STYLE 表（含 LongFangSong）
    QDoubleSpinBox *sTextHeight;        // 字号（字高 mm）：Text/MText/Fcf/MLeader/Table→radius；Dimension→dimTextHeight(0=派生)
    QDoubleSpinBox *sWidthFactor;       // 宽度因子（仅 Text/MText 语义明确）：1.0=不变形
    QComboBox *cTextAlign;              // 9 点对齐（仅 Text/MText）
    // 公差字段与单标注标准覆盖（满足"用户可在界面设置公差表达规则"）
    QDoubleSpinBox *sTolUp, *sTolLo;    // 上偏差(+)/下偏差(-)
    QLineEdit *eFit;                    // 配合代号（如 H7 / g6）
    QComboBox *cDimStd;                // 单标注标准覆盖（GB/T 4458 ↔ ISO 129）
    // 多边形专属：边数、边长、内接圆半径、外接圆半径
    QSpinBox *sPolySides;
    QDoubleSpinBox *sPolySideLen, *sPolyInRadius, *sPolyCircRadius;
    QPushButton *bColor;
    QComboBox *cWidth;                 // 线宽档位
    QPushButton *bWidthAuto;           // 「恢复默认」：清除手动覆盖，线宽随线型派生
    QComboBox *cLineStyle;             // 线型：实线/虚线/点划线/双点划线
    QCheckBox *cByLayer;               // ByLayer 动态解析开关（勾选=随层；取消=本图元快照覆盖）
    QWidget *presetRow;                // 预设色一排小方块
    QColor curColor_;
    void apply();                      // 名称/图层/颜色/半径/文本（不含线宽/线型，见下方专方法）
    void applyColor();                 // 改颜色（预设/自定义）-> 自动转 override(byLayer=false)
    void applyWidth();                 // 改线宽下拉 -> 手动覆盖(auto=false)
    void applyStyle();                 // 改线型下拉 -> 自动模式时线宽跟随派生
    void applyByLayer();               // 勾选/取消 ByLayer：转动态解析或固化当前显示为快照覆盖
    void restoreDefaultWidth();        // “恢复默认”按钮 -> 清除手动覆盖(auto=true)
    void applyCartesian();             // 改了起点或终点 -> 反算长度与夹角（联动传播）
    void applyPolar();                 // 改了长度或夹角 -> 反算终点（联动传播）
    void applyDimValue();              // 标注数值改变 -> 驱动源图元几何并联动
    void applyTolerance();              // 改公差/单标注标准 -> 写回并刷新标注文字
    void applyPoly();                  // 多边形属性改变 -> 以质心为基点重新生成顶点
    void refreshDerived();             // 由当前起终点刷新长度/夹角显示（不触发写回）
    void refreshPolyDerived();         // 刷新多边形派生属性显示（不触发写回）
    void clearFields();
    void setColor(const QColor& c);    // 统一走这里，保证按钮底色与 curColor_ 不脱节
    void setEnabledFields(bool on);
    void showRow(QWidget* field, bool on);
};
} // namespace SketchCAD
