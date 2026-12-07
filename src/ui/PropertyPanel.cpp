#include "core/I18n.h"
#include "PropertyPanel.h"
#include "core/SketchModel.h"
#include "core/Element.h"
#include "core/Geometry.h"
#include "core/LineStyleConfig.h"
#include "ui/icons.h"
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <QLabel>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QPushButton>
#include <QToolButton>
#include <QComboBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QFrame>
#include <QEvent>
#include <QColorDialog>
#include <QGroupBox>
#include <QSignalBlocker>

namespace SketchCAD {

// 属性面板标签列可收缩（见构造函数）：宽度不足时以省略号收尾，避免长标签
// （如「与X轴夹角」）把字段列挤到容器外、导致右侧控件溢出。
// 全文单独存于 _fullText 属性，重译与动态改名后仍能正确重新省略。
void setElidedLabel(QLabel* lb, const QString& text) {
    if (!lb) return;
    lb->setProperty("_fullText", text);
    lb->setToolTip(text);
    const QFontMetrics fm(lb->font());
    lb->setText(fm.elidedText(text, Qt::ElideRight, qMax(10, lb->width())));
}

// 标签宽度变化时按新宽度重算省略号（全文存于 _fullText）。
bool PropertyPanel::eventFilter(QObject* obj, QEvent* ev) {
    if (ev && ev->type() == QEvent::Resize) {
        if (auto* lb = qobject_cast<QLabel*>(obj)) {
            if (lb->property("_fullText").isValid())
                setElidedLabel(lb, lb->property("_fullText").toString());
        }
    }
    return QWidget::eventFilter(obj, ev);
}

// 属性面板里的预设色板（与工具条同一套配色，避免两处色号不一致）
static const QVector<QColor>& kPresets() {
    static const QVector<QColor> v = {
        QColor(0x1A, 0x1D, 0x28), QColor(0xD1, 0x4B, 0x3F), QColor(0x2B, 0x59, 0xA8),
        QColor(0x2E, 0x8B, 0x57), QColor(0xE6, 0x91, 0x38), QColor(0x7E, 0x57, 0xC2),
        QColor(0x00, 0x96, 0xA0), QColor(0x80, 0x86, 0x90),
    };
    return v;
}

PropertyPanel::PropertyPanel(SketchModel* m, QWidget* p)
    : QWidget(p), model_(m) {
    // 表单行数随图元类型变化（最多 20+ 行），直接铺在面板上会把「属性面板/AI/协同」
    // 三个页共用的 QTabWidget 的最小高度顶大，导致右栏其它面板（含底部输入行）被挤出视口。
    // 这里改为：表单放进可滚动的内容区，面板本体只保留滚动区，
    // 最小高度因此固定在一个小值，剩余空间由滚动区内部按需滚动。
    auto* content = new QWidget(this);
    form_ = new QFormLayout(content);
    form_->setContentsMargins(6, 6, 6, 6);
    // 字段列可压缩：窄栏时字段先让位给标签列，避免右侧控件被裁到容器外。
    form_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form_->setRowWrapPolicy(QFormLayout::DontWrapRows);
    form_->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // 内容区允许比视口窄：随视口收缩而不是撑出横向滚动条，
    // 这样标签列与字段列都在可视范围内（溢出表现为滚动条而非裁切）。
    content->setMinimumWidth(0);
    scroll->setWidget(content);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(scroll);
    lId = new QLabel("-"); lType = new QLabel("-");
    eName = new QLineEdit(); eLayer = new QLineEdit("0");
    eText = new QLineEdit();
    sDimValue = new QDoubleSpinBox();
    sDimValue->setRange(0.0, 1e7);
    sDimValue->setDecimals(3);
    sDimValue->setSuffix(QStringLiteral(" mm"));

    // ---- 公差字段 + 单标注标准覆盖 ----
    sTolUp = new QDoubleSpinBox();
    sTolLo = new QDoubleSpinBox();
    for (auto* s : {sTolUp, sTolLo}) {
        s->setRange(-1e4, 1e4);
        s->setDecimals(3);
        s->setSuffix(QStringLiteral(" mm"));
    }
    sTolUp->setPrefix(QStringLiteral("+"));
    sTolLo->setPrefix(QStringLiteral("-"));
    eFit = new QLineEdit();
    eFit->setPlaceholderText(SketchCAD::I18n::t(QString::fromUtf8("如 H7 / g6")));
    cDimStd = new QComboBox();
    cDimStd->addItem(SketchCAD::I18n::t(QString::fromUtf8("GB/T 4458（国标）")), (int)DimensionStandard::GBT);
    cDimStd->addItem(SketchCAD::I18n::t(QString::fromUtf8("ISO 129（国际）")),  (int)DimensionStandard::ISO);

    // ---- 文字样式（字体）：取自模型 STYLE 表，运行时随表刷新 ----
    cTextStyle = new QComboBox();
    cTextStyle->setToolTip(SketchCAD::I18n::t(QString::fromUtf8("文字样式（字体）：引用 STYLE 表；修改样式将同步更新所有引用它的文字")));
    // ---- 字号（字高 mm）----
    sTextHeight = new QDoubleSpinBox();
    sTextHeight->setRange(0.0, 1000.0);
    sTextHeight->setDecimals(2);
    sTextHeight->setSuffix(QStringLiteral(" mm"));
    // ---- 宽度因子（仅 Text/MText 明确语义）----
    sWidthFactor = new QDoubleSpinBox();
    sWidthFactor->setRange(0.1, 10.0);
    sWidthFactor->setDecimals(2);
    sWidthFactor->setSingleStep(0.05);
    // ---- 9 点对齐（仅 Text/MText）----
    cTextAlign = new QComboBox();
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("左上")), 0);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("中上")), 1);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("右上")), 2);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("左中")), 3);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("中心")), 4);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("右中")), 5);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("左下")), 6);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("中下")), 7);
    cTextAlign->addItem(SketchCAD::I18n::t(QString::fromUtf8("右下")), 8);

    sX = new QDoubleSpinBox(); sY  = new QDoubleSpinBox();
    sX2 = new QDoubleSpinBox(); sY2 = new QDoubleSpinBox();
    sLen = new QDoubleSpinBox(); sAng = new QDoubleSpinBox();
    sR = new QDoubleSpinBox();
    for (auto* s : {sX, sY, sX2, sY2, sR}) {
        s->setRange(-1e6, 1e6); s->setDecimals(3); s->setSuffix(" mm");
    }
    // 长度不允许为负：负长度在几何上没有意义，方向由夹角表达。
    sLen->setRange(0.0, 1e7); sLen->setDecimals(3); sLen->setSuffix(" mm");
    // 夹角用 [0,360) 而不是 (-180,180]，是因为工程图上报角度习惯从 X 轴正向逆时针计数；
    // wrapping 打开后，在 359.9 上再按一下上箭头会回到 0，符合圆周语义。
    sAng->setRange(0.0, 360.0); sAng->setDecimals(3); sAng->setSuffix(QStringLiteral(" °"));
    sAng->setWrapping(true);

    // ---- 多边形专属属性 ----
    sPolySides = new QSpinBox();
    sPolySides->setRange(3, 100);
    sPolySides->setSuffix(QStringLiteral(" 边"));

    sPolySideLen = new QDoubleSpinBox();
    sPolyInRadius = new QDoubleSpinBox();
    sPolyCircRadius = new QDoubleSpinBox();
    for (auto* s : {sPolySideLen, sPolyInRadius, sPolyCircRadius}) {
        s->setRange(0.0, 1e7); s->setDecimals(3); s->setSuffix(" mm");
    }

    // ---- 线宽 ----
    cWidth = new QComboBox();
    cWidth->setIconSize(QSize(24, 16));
    for (double px : {1.0, 2.0, 3.0, 5.0})
        cWidth->addItem(icons::widthBar(px), SketchCAD::I18n::t(QString::fromUtf8(lineWidthName(px))), px);
    // 恢复默认线宽：清除手动覆盖，线宽改由线型派生（见 LineStyleConfig）
    bWidthAuto = new QPushButton(SketchCAD::I18n::t(QString::fromUtf8("恢复默认")));
    bWidthAuto->setToolTip(SketchCAD::I18n::t(QString::fromUtf8("清除手动线宽，恢复为当前线型对应的默认档位")));

    // ---- 线型 ----
    cLineStyle = new QComboBox();
    cLineStyle->setIconSize(QSize(48, 16));
    for (int i = 0; i < kLineStyleCount; ++i) {
        LineStyle ls = (LineStyle)i;
        cLineStyle->addItem(icons::lineStyleIcon(ls),
                           SketchCAD::I18n::t(QString::fromUtf8(lineStyleName(ls))), i);
    }

    // ---- ByLayer 动态解析开关 ----
    // 勾选：渲染/打印时实时取所属图层属性（改图层色全层联动）；
    // 取消：本图元以自身快照为覆盖值（override）。
    cByLayer = new QCheckBox(SketchCAD::I18n::t(QString::fromUtf8("随图层(ByLayer)")));
    cByLayer->setToolTip(SketchCAD::I18n::t(QString::fromUtf8("勾选后颜色/线型/线宽随所属图层变化；取消则冻结为当前显示值")));

    // ---- 颜色：一行预设色块 + 自定义按钮 ----
    bColor = new QPushButton(SketchCAD::I18n::t(QString::fromUtf8("自定义...")));
    bColor->setAutoFillBackground(true);

    presetRow = new QWidget();
    auto* prl = new QHBoxLayout(presetRow);
    prl->setContentsMargins(0, 0, 0, 0);
    prl->setSpacing(2);
    for (const QColor& c : kPresets()) {
        auto* b = new QToolButton(presetRow);
        b->setIcon(icons::swatch(c));
        b->setIconSize(QSize(18, 18));
        b->setAutoRaise(true);
        b->setToolTip(c.name().toUpper());
        connect(b, &QToolButton::clicked, this, [this, c] { setColor(c); applyColor(); });
        prl->addWidget(b);
    }
    prl->addStretch();

    labX = new QLabel(SketchCAD::I18n::t(QString::fromUtf8("起点 X")));
    labY = new QLabel(SketchCAD::I18n::t(QString::fromUtf8("起点 Y")));

    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("编号")), lId);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("类型")), lType);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("名称")), eName);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("图层")), eLayer);
    form_->addRow(labX, sX);
    form_->addRow(labY, sY);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("终点 X")), sX2);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("终点 Y")), sY2);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("长度")), sLen);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("与X轴夹角")), sAng);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("半径")), sR);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("边数")), sPolySides);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("边长")), sPolySideLen);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("内接圆半径")), sPolyInRadius);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("外接圆半径")), sPolyCircRadius);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("标注文本")), eText);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("文字样式")), cTextStyle);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("字号")), sTextHeight);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("宽度因子")), sWidthFactor);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("对齐方式")), cTextAlign);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("尺寸值")), sDimValue);
    // 公差表达规则（需用户手动填值；具体注写形式随"单标注标准"切换：GB/T 默认无、ISO 默认极限偏差）
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("上偏差 +")), sTolUp);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("下偏差 -")), sTolLo);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("配合代号")), eFit);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("标注标准")), cDimStd);
    // 线宽：下拉框 + “恢复默认”按钮（清除手动覆盖，回到线型派生档位）
    // 窄面板下这一行放不下会让「恢复默认」按钮溢出容器右缘，故下拉框可压缩、
    // 按钮保留自身最小宽度，并允许整行横向滚动（滚动区已设 ScrollBarAsNeeded）。
    auto* wRow = new QWidget();
    auto* wLay = new QHBoxLayout(wRow);
    wLay->setContentsMargins(0, 0, 0, 0); wLay->setSpacing(6);
    cWidth->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // 窄栏时先压下拉框
    cWidth->setMinimumWidth(48);
    bWidthAuto->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    wLay->addWidget(cWidth, 1);
    wLay->addWidget(bWidthAuto);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("线宽")), wRow);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("线型")), cLineStyle);
    form_->addRow(QStringLiteral("ByLayer"), cByLayer);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("常用色")), presetRow);
    form_->addRow(SketchCAD::I18n::t(QString::fromUtf8("颜色")), bColor);
    // 字段控件统一「可压缩」策略：窄栏时 QFormLayout 优先压缩字段列，
    // 标签列保持完整文案，避免字段控件（右缘的「自定义...」等）溢出容器。
    for (int i = 0; i < form_->count(); ++i) {
        QLayoutItem* item = form_->itemAt(i);
        if (!item) continue;
        auto* w = qobject_cast<QWidget*>(item->widget());
        if (!w) continue;
        const QSizePolicy::Policy hp = w->sizePolicy().horizontalPolicy();
        if (hp == QSizePolicy::Fixed || hp == QSizePolicy::Minimum) {
            w->setSizePolicy(QSizePolicy::Preferred, w->sizePolicy().verticalPolicy());
        }
    }
    // 标签列同样可压缩并启用省略号：QFormLayout 的标签列宽默认等于最长标签
    // （如「与X轴夹角」），不可收缩会把字段列挤到容器外（右侧「自定义...」按钮溢出）。
    // 这里让标签列参与收缩，宽度不足时以省略号收尾，保证字段控件始终在视口内。
    // 全文单独存于 _fullText 属性：省略号只是显示态，重译（retranslate）后仍能取回完整文案。
    for (int i = 0; i < form_->count(); ++i) {
        QLayoutItem* item = form_->itemAt(i);
        if (!item) continue;
        auto* label = qobject_cast<QLabel*>(item->widget());
        if (!label) continue;
        label->setMinimumWidth(40);
        label->setSizePolicy(QSizePolicy::Ignored, label->sizePolicy().verticalPolicy());
        label->setProperty("_fullText", label->text());
        // resizeEvent 是 protected，不能直接连接；用事件过滤器监听 Resize。
        label->installEventFilter(this);
    }

    connect(eName, &QLineEdit::editingFinished, this, &PropertyPanel::apply);
    connect(eLayer, &QLineEdit::editingFinished, this, &PropertyPanel::apply);
    connect(eText, &QLineEdit::editingFinished, this, &PropertyPanel::apply);
    // 文字样式/字号/宽度因子/对齐：改动经 apply 写回图元字段（styleName / radius 或 dimTextHeight / widthFactor / textAlign）
    connect(cTextStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PropertyPanel::apply);
    connect(sTextHeight, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::apply);
    connect(sWidthFactor, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::apply);
    connect(cTextAlign, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PropertyPanel::apply);
    // 数值输入框使用 editingFinished（回车或失焦时触发），而非 valueChanged（每输入一位数字就触发），
    // 避免用户输入"120"时先以"1"再以"12"修改图元。
    connect(sDimValue, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyDimValue);
    connect(sTolUp, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyTolerance);
    connect(sTolLo, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyTolerance);
    connect(eFit, &QLineEdit::editingFinished, this, &PropertyPanel::applyTolerance);
    connect(cDimStd, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PropertyPanel::applyTolerance);
    connect(sR, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::apply);
    for (auto* s : {sX, sY, sX2, sY2})
        connect(s, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyCartesian);
    for (auto* s : {sLen, sAng})
        connect(s, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyPolar);
    // 多边形属性：边数、边长、内接圆半径、外接圆半径（回车或失焦时触发）
    connect(sPolySides, &QSpinBox::editingFinished, this, &PropertyPanel::applyPoly);
    for (auto* s : {sPolySideLen, sPolyInRadius, sPolyCircRadius})
        connect(s, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::applyPoly);
    connect(cWidth, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PropertyPanel::applyWidth);
    connect(cLineStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PropertyPanel::applyStyle);
    connect(cByLayer, &QCheckBox::toggled, this, &PropertyPanel::applyByLayer);
    connect(bWidthAuto, &QPushButton::clicked, this, &PropertyPanel::restoreDefaultWidth);
    connect(bColor, &QPushButton::clicked, this, [this] {
        QColor c = QColorDialog::getColor(curColor_, this, QStringLiteral("选择图元颜色"));
        if (c.isValid()) { setColor(c); applyColor(); }
    });

    clearFields();
}

void PropertyPanel::onDefaultStyleChanged(const QColor&, double) {
    if (curId_ < 0) clearFields();   // 未选中图元时，回显新的默认值
}

void PropertyPanel::onDefaultLineStyleChanged(int) {
    if (curId_ < 0) clearFields();
}

void PropertyPanel::setColor(const QColor& c) {
    curColor_ = c;
    // 底色深时用白字，否则按钮上的"自定义..."会看不清
    const QString fg = (c.lightness() < 128) ? QStringLiteral("#FFFFFF") : QStringLiteral("#1A1D28");
    bColor->setStyleSheet(QStringLiteral("background-color:%1; color:%2").arg(c.name(), fg));
}

// QFormLayout 的整行显隐：连标签一起收掉，否则会留下一排孤儿标签
void PropertyPanel::showRow(QWidget* field, bool on) {
    if (!field) return;
    field->setVisible(on);
    if (QWidget* lb = form_->labelForField(field)) lb->setVisible(on);
}

// 语言切换：重译表单静态行标签。用 labelForField 反查构造时 addRow 生成的标签并重设文本；
// 动态字段值（坐标/名称/文本/公差）由 load()/onSelectionChanged 下次刷新时重算，此处不动。
void PropertyPanel::retranslate() {
    // 标签列可收缩（见构造函数）：显示态可能是省略号，全文另存于 _fullText。
    // 重译时必须同时更新 _fullText，否则省略计算会基于旧语言文本。
    auto relabel = [this](QWidget* field, const char* zh) {
        if (QLabel* lb = qobject_cast<QLabel*>(form_->labelForField(field)))
            setElidedLabel(lb, SketchCAD::I18n::t(QString::fromUtf8(zh)));
    };
    relabel(lId,         "编号");
    relabel(lType,       "类型");
    relabel(eName,       "名称");
    relabel(eLayer,      "图层");
    relabel(sX,          "起点 X");
    relabel(sY,          "起点 Y");
    relabel(sX2,         "终点 X");
    relabel(sY2,         "终点 Y");
    relabel(sLen,        "长度");
    relabel(sAng,        "与X轴夹角");
    relabel(sR,          "半径");
    relabel(sPolySides,  "边数");
    relabel(sPolySideLen,"边长");
    relabel(sPolyInRadius,   "内接圆半径");
    relabel(sPolyCircRadius, "外接圆半径");
    relabel(eText,       "标注文本");
    relabel(cTextStyle,  "文字样式");
    relabel(sTextHeight, "字号");
    relabel(sWidthFactor,"宽度因子");
    relabel(cTextAlign,  "对齐方式");
    relabel(sDimValue,   "尺寸值");
    relabel(sTolUp,      "上偏差 +");
    relabel(sTolLo,      "下偏差 -");
    relabel(eFit,        "配合代号");
    relabel(cDimStd,     "标注标准");
    relabel(cWidth,      "线宽");
    relabel(cLineStyle,  "线型");
    relabel(cByLayer,    "ByLayer");
    relabel(bColor,      "颜色");
    // 「起点/基点 X/Y」随图元类型切换，交给当前刷新逻辑重算
    for (QLabel* lb : {labX, labY}) {
        if (lb) setElidedLabel(lb, lb->property("_fullText").toString());
    }
    // 预设色板/线型下拉里的条目（含线型名）由 load() 重建，无需在此处理
}

void PropertyPanel::clearFields() {
    updating_ = true;
    lId->setText("-"); lType->setText("-");
    eName->clear(); eLayer->setText("0"); eText->clear();
    sDimValue->setValue(0);
    sTolUp->setValue(0); sTolLo->setValue(0); eFit->clear();
    cDimStd->setCurrentIndex(0);
    for (auto* s : {sX, sY, sX2, sY2, sLen, sAng, sR}) s->setValue(0);
    sPolySides->setValue(3);
    for (auto* s : {sPolySideLen, sPolyInRadius, sPolyCircRadius}) s->setValue(0);
    setElidedLabel(labX, SketchCAD::I18n::t(QString::fromUtf8("起点 X")));
    setElidedLabel(labY, SketchCAD::I18n::t(QString::fromUtf8("起点 Y")));
    for (QWidget* w : {(QWidget*)sX2, (QWidget*)sY2, (QWidget*)sLen,
                       (QWidget*)sAng, (QWidget*)sR, (QWidget*)eText, (QWidget*)sDimValue,
                       (QWidget*)sTolUp, (QWidget*)sTolLo, (QWidget*)eFit, (QWidget*)cDimStd,
                       (QWidget*)sPolySides, (QWidget*)sPolySideLen,
                       (QWidget*)sPolyInRadius, (QWidget*)sPolyCircRadius,
                       (QWidget*)cTextStyle, (QWidget*)sTextHeight,
                       (QWidget*)sWidthFactor, (QWidget*)cTextAlign})
        showRow(w, false);
    cWidth->setCurrentIndex(0);
    cLineStyle->setCurrentIndex((int)model_->defaultLineStyle());
    bWidthAuto->setEnabled(false);   // 无选中图元时“恢复默认”无意义
    // 无选中时展示模型的"新图元默认样式"，面板不会是一片空白，
    // 也让用户能直观看到「接下来画出来会是什么样」。
    setColor(model_->defaultColor());
    int di = cWidth->findData(model_->defaultWidth());
    if (di >= 0) cWidth->setCurrentIndex(di);
    setEnabledFields(false);
    updating_ = false;
}

// 无选中图元时，几何相关的输入框禁用，避免用户在空面板上做无效输入
void PropertyPanel::setEnabledFields(bool on) {
    for (QWidget* w : {(QWidget*)eName, (QWidget*)eLayer, (QWidget*)eText,
                       (QWidget*)sX, (QWidget*)sY, (QWidget*)sX2, (QWidget*)sY2,
                       (QWidget*)sLen, (QWidget*)sAng, (QWidget*)sR, (QWidget*)sDimValue,
                       (QWidget*)sTolUp, (QWidget*)sTolLo, (QWidget*)eFit, (QWidget*)cDimStd,
                       (QWidget*)sPolySides, (QWidget*)sPolySideLen,
                       (QWidget*)sPolyInRadius, (QWidget*)sPolyCircRadius,
                       (QWidget*)cTextStyle, (QWidget*)sTextHeight,
                       (QWidget*)sWidthFactor, (QWidget*)cTextAlign})
        w->setEnabled(on);
}

void PropertyPanel::load(int id) {
    const Element* e = model_->element(id);
    if (!e) { clearFields(); curId_ = -1; return; }
    updating_ = true;
    curId_ = id;
    setColor(e->color);
    lId->setText("#" + QString::number(e->id));
    lType->setText(SketchCAD::I18n::t(e->typeName()));
    eName->setText(e->name);
    eLayer->setText(e->layer);

    const bool isLine = (e->type == ElementType::Line);
    const bool hasR   = (e->type == ElementType::Circle || e->type == ElementType::Arc);
    const bool isDim  = (e->type == ElementType::Dimension);
    const bool isText = (e->type == ElementType::Text);
    const bool isMText = (e->type == ElementType::MText);
    const bool isFcf  = (e->type == ElementType::Fcf);
    const bool isMLeader = (e->type == ElementType::MLeader);
    const bool isTable = (e->type == ElementType::Table);
    const bool isPoly = (e->type == ElementType::Polygon && e->pts.size() >= 3);
    const bool isTextLike = isText || isMText || isDim || isFcf || isMLeader || isTable;

    if (!e->pts.empty()) { sX->setValue(e->pts[0].x); sY->setValue(e->pts[0].y); }
    setElidedLabel(labX, isLine ? SketchCAD::I18n::t(QString::fromUtf8("起点 X"))
                                : SketchCAD::I18n::t(QString::fromUtf8("基点 X")));
    setElidedLabel(labY, isLine ? SketchCAD::I18n::t(QString::fromUtf8("起点 Y"))
                                : SketchCAD::I18n::t(QString::fromUtf8("基点 Y")));

    // 直线：终点 + 长度 + 夹角。长度与夹角是「派生属性」，
    // 既能被读出来，也能被改回去（改完反算终点），这才叫真正的可编辑。
    if (isLine && e->pts.size() >= 2) {
        sX2->setValue(e->pts[1].x); sY2->setValue(e->pts[1].y);
        sLen->setValue(geo::segLength(e->pts[0], e->pts[1]));
        sAng->setValue(geo::segAngleDeg(e->pts[0], e->pts[1]));
    }
    showRow(sX2, isLine); showRow(sY2, isLine);
    showRow(sLen, isLine); showRow(sAng, isLine);

    showRow(sR, hasR); sR->setValue(e->radius);
    showRow(eText, isDim || isText || isMText);
    eText->setText(e->text);
    // 文本类图元的"文本"行标签随类型更贴切
    {
        QString lbl = QStringLiteral("文本");
        if (isDim) lbl = QStringLiteral("标注文本");
        else if (isMText) lbl = QStringLiteral("多行文本");
        if (QLabel* lb = qobject_cast<QLabel*>(form_->labelForField(eText)))
            lb->setText(lbl);
    }
    // ---- 文字样式 / 字号 / 宽度因子 / 对齐（需求 C：文字图元属性面板可编辑）----
    // 文字样式下拉：取自模型 STYLE 表（含 LongFangSong），随表实时刷新
    cTextStyle->clear();
    for (int i = 0; i < model_->textStyleCount(); ++i)
        cTextStyle->addItem(model_->textStyleAt(i).name);

    showRow(cTextStyle, isTextLike);
    showRow(sTextHeight, isTextLike);
    showRow(sWidthFactor, isText || isMText);
    showRow(cTextAlign, isText || isMText);

    if (isTextLike) {
        // 当前样式名；空（旧档未关联）回落 "Standard"（系统默认字体），与渲染解析一致
        const QString curStyle = e->styleName.isEmpty() ? QStringLiteral("Standard") : e->styleName;
        int si = cTextStyle->findText(curStyle);
        if (si < 0) si = cTextStyle->findText(QStringLiteral("Standard"));
        if (si < 0 && cTextStyle->count() > 0) si = 0;
        cTextStyle->setCurrentIndex(si >= 0 ? si : 0);
    }
    if (isTextLike) {
        QSignalBlocker bh(sTextHeight);
        // Dimension：dimTextHeight 覆盖字高；0=随图幅/标准派生。其余图元：radius=字高(mm)
        if (isDim) sTextHeight->setValue(e->dimTextHeight);
        else       sTextHeight->setValue(e->radius > 0.1 ? e->radius : 3.5);
        if (QLabel* lb = qobject_cast<QLabel*>(form_->labelForField(sTextHeight)))
            lb->setText(isDim ? SketchCAD::I18n::t(QString::fromUtf8("字号(0=派生)")) : SketchCAD::I18n::t(QString::fromUtf8("字号")));
    }
    if (isText || isMText) {
        QSignalBlocker bw(sWidthFactor), ba(cTextAlign);
        sWidthFactor->setValue(e->widthFactor > 0 ? e->widthFactor : 1.0);
        int ai = cTextAlign->findData(e->textAlign);
        if (ai < 0) ai = 0;
        cTextAlign->setCurrentIndex(ai);
    }

    showRow(sDimValue, isDim);
    showRow(sTolUp, isDim);
    showRow(sTolLo, isDim);
    showRow(eFit, isDim);
    showRow(cDimStd, isDim);
    if (isDim) {
        const double v = geo::measureDimension(*e);
        QSignalBlocker b(sDimValue);
        sDimValue->setValue(v);
        // 角度标注用度作后缀，其余用毫米
        sDimValue->setSuffix(e->dtype == DimensionType::Angle
                                 ? QStringLiteral(" °") : QStringLiteral(" mm"));
        // 没有关联源图元(refA)的标注通常不可驱动几何；但角度标注通过坐标锚定（pts 与图元端点重合）
        // 即可驱动，故 refA<0 时仅角度标注仍允许编辑（与 driveDimension 角度分支一致）。
        sDimValue->setEnabled(e->refA >= 0 || e->dtype == DimensionType::Angle);

        // 公差字段与单标注标准覆盖
        QSignalBlocker b1(sTolUp), b2(sTolLo), b3(eFit), b4(cDimStd);
        sTolUp->setValue(e->tolUpper);
        sTolLo->setValue(e->tolLower);
        eFit->setText(e->fitCode);
        cDimStd->setCurrentIndex((e->standard == DimensionStandard::ISO) ? 1 : 0);
    }

    // 多边形：边数、边长、内接圆半径、外接圆半径
    // 从顶点序列计算质心、外接圆半径（质心到首顶点距离）、边长（首条边）、
    // 内接圆半径（质心到首条边中点的距离）。
    if (isPoly) {
        const int n = static_cast<int>(e->pts.size());
        sPolySides->setValue(n);

        // 质心
        Vec3 centroid(0, 0, 0);
        for (const auto& p : e->pts) { centroid.x += p.x; centroid.y += p.y; }
        centroid.x /= n; centroid.y /= n;

        // 外接圆半径 = 质心到首顶点的距离
        const double circR = std::hypot(e->pts[0].x - centroid.x, e->pts[0].y - centroid.y);

        // 边长 = 首条边长度
        const double sideLen = e->pts[0].distTo(e->pts[1]);

        // 内接圆半径 = 质心到首条边中点的距离
        const Vec3 edgeMid((e->pts[0].x + e->pts[1].x) * 0.5,
                           (e->pts[0].y + e->pts[1].y) * 0.5);
        const double inR = std::hypot(edgeMid.x - centroid.x, edgeMid.y - centroid.y);

        sPolySideLen->setValue(sideLen);
        sPolyInRadius->setValue(inR);
        sPolyCircRadius->setValue(circR);
    }
    showRow(sPolySides, isPoly);
    showRow(sPolySideLen, isPoly);
    showRow(sPolyInRadius, isPoly);
    showRow(sPolyCircRadius, isPoly);

    // 面板显示"实际生效"属性：ByLayer 开时用图层解析值（与画布一致），关时用本图元快照覆盖值。
    const Element disp = model_->resolveElement(*e);
    int wi = cWidth->findData(disp.effectiveLineWidth());
    cWidth->setCurrentIndex(wi >= 0 ? wi : 0);
    cLineStyle->setCurrentIndex((int)disp.lineStyle);
    setColor(disp.color);
    // 已处于默认档位时禁用“恢复默认”，避免无意义操作
    bWidthAuto->setEnabled(!e->lineWidthAuto);
    cByLayer->setChecked(e->byLayer);
    setEnabledFields(true);
    updating_ = false;
}

void PropertyPanel::refreshDerived() {
    const Element* e = model_->element(curId_);
    if (!e || e->type != ElementType::Line || e->pts.size() < 2) return;
    QSignalBlocker b1(sLen), b2(sAng);
    sLen->setValue(geo::segLength(e->pts[0], e->pts[1]));
    sAng->setValue(geo::segAngleDeg(e->pts[0], e->pts[1]));
}

void PropertyPanel::apply() {
    if (updating_) return;
    if (curId_ < 0) {
        // 没有选中图元时，面板上的线宽/颜色/线型改动作用到"新图元默认样式"，
        // 这样属性面板既能改已有图元，也能当作绘制前的样式设置器。
        model_->setDefaultColor(curColor_);
        model_->setDefaultWidth(cWidth->currentData().toDouble());
        model_->setDefaultLineStyle((LineStyle)cLineStyle->currentIndex());
        return;
    }
    // 名称/图层/半径/文本。颜色由 applyColor 专门处理（改色自动转 override），
    // 线宽与线型由 applyWidth/applyStyle 处理，避免改名等无关编辑误改颜色快照。
    model_->updateElementLinked(curId_, [this](Element& e) {
        e.name = eName->text();
        e.layer = eLayer->text();
        if (e.type == ElementType::Circle || e.type == ElementType::Arc) e.radius = sR->value();
        if (e.type == ElementType::Dimension || e.type == ElementType::Text
            || e.type == ElementType::MText) e.text = eText->text();
        // 文字样式与字号（需求 C：属性面板可查看/修改文字字体、字号等）
        const bool textLike = (e.type == ElementType::Text || e.type == ElementType::MText ||
                               e.type == ElementType::Dimension || e.type == ElementType::Fcf ||
                               e.type == ElementType::MLeader || e.type == ElementType::Table);
        if (textLike) {
            e.styleName = cTextStyle->currentText();   // 引用 STYLE 表（含 LongFangSong）
        }
        if (e.type == ElementType::Text || e.type == ElementType::MText ||
            e.type == ElementType::Fcf || e.type == ElementType::MLeader ||
            e.type == ElementType::Table) {
            e.radius = sTextHeight->value();           // 字高(mm)
        }
        if (e.type == ElementType::Dimension) {
            e.dimTextHeight = sTextHeight->value();    // 字高覆盖；0=随图幅/标准派生
        }
        if (e.type == ElementType::Text || e.type == ElementType::MText) {
            e.widthFactor = sWidthFactor->value();
            e.textAlign   = cTextAlign->currentData().toInt();
        }
    });
}

// 改颜色（预设色块或自定义）：按需求"属性面板单改图元自动转为 override"，
// 即颜色一旦被显式指定，立即脱离 ByLayer、把当前颜色固化为本图元快照覆盖值。
void PropertyPanel::applyColor() {
    if (updating_ || curId_ < 0) return;
    const QColor c = curColor_;
    model_->updateElementLinked(curId_, [c](Element& e) {
        e.color = c;
        e.byLayer = false;
    });
    load(curId_);   // 刷新 ByLayer 勾选态与线宽/线型下拉
}

// 改线宽下拉：固定为手动覆盖（lineWidthAuto=false），后续改线型不再自动改回线宽；
// 同时脱离 ByLayer（单改即转 override）
void PropertyPanel::applyWidth() {
    if (updating_ || curId_ < 0) return;
    const double px = cWidth->currentData().toDouble();
    model_->updateElementLinked(curId_, [px](Element& e) {
        e.lineWidth = px;
        e.lineWidthAuto = false;
        e.byLayer = false;
    });
    load(curId_);
}

// 改线型下拉：若仍为自动模式，线宽跟随新线型的默认档位派生；手动覆盖则保持不变；
// 同时脱离 ByLayer（单改即转 override）
void PropertyPanel::applyStyle() {
    if (updating_ || curId_ < 0) return;
    const LineStyle ls = (LineStyle)cLineStyle->currentIndex();
    model_->updateElementLinked(curId_, [ls](Element& e) {
        e.lineStyle = ls;
        e.byLayer = false;
        if (e.lineWidthAuto) e.lineWidth = LineStyleConfig::instance().defaultWidth(ls);
    });
    load(curId_);   // 刷新宽度下拉框与“恢复默认”按钮状态
}

// “恢复默认”按钮：清除手动覆盖，线宽改由线型派生
void PropertyPanel::restoreDefaultWidth() {
    if (curId_ < 0) return;
    model_->updateElementLinked(curId_, [](Element& e) { e.lineWidthAuto = true; });
    load(curId_);
}

// 勾选/取消 ByLayer：
//  - 勾选(on)：恢复动态解析，e.byLayer=true。快照值保留但不再被使用（改图层色即全层联动）。
//  - 取消(off)：冻结为覆盖值，e.byLayer=false，并把面板当前显示（即已解析/当前预览）的颜色、
//    线宽、线型写入快照，使图元外观"看起来不变"但脱离图层控制。
void PropertyPanel::applyByLayer() {
    if (updating_ || curId_ < 0) return;
    const bool on = cByLayer->isChecked();
    const QColor c = curColor_;
    const double w = cWidth->currentData().toDouble();
    const LineStyle ls = (LineStyle)cLineStyle->currentIndex();
    model_->updateElementLinked(curId_, [on, c, w, ls](Element& e) {
        if (on) {
            e.byLayer = true;
        } else {
            e.byLayer = false;
            e.color = c;
            e.lineWidth = w;
            e.lineWidthAuto = false;
            e.lineStyle = ls;
        }
    });
    load(curId_);
}

// 用户直接改了起点/终点坐标：写回坐标，再把长度与夹角刷新成新值
// 使用联动更新：端点移动时自动带动端点重合的其他图元一起移动
void PropertyPanel::applyCartesian() {
    if (updating_ || curId_ < 0) return;
    const Element* cur = model_->element(curId_);
    if (!cur) return;
    const bool isLine = (cur->type == ElementType::Line);
    model_->updateElementLinked(curId_, [this, isLine](Element& e) {
        if (!e.pts.empty()) { e.pts[0].x = sX->value(); e.pts[0].y = sY->value(); }
        if (isLine && e.pts.size() >= 2) { e.pts[1].x = sX2->value(); e.pts[1].y = sY2->value(); }
    });
    refreshDerived();
}

// 用户改了长度或夹角：以质心（中点）为固定基点，两端点对称伸缩/旋转
// 需求：质心基点原则 —— 直线以中点为基点，修改长度时中点位置不变，两端点对称伸缩
void PropertyPanel::applyPolar() {
    if (updating_ || curId_ < 0) return;
    const Element* cur = model_->element(curId_);
    if (!cur || cur->type != ElementType::Line || cur->pts.size() < 2) return;

    // 当前中点（质心），修改过程中保持不变
    const Vec3 mid((cur->pts[0].x + cur->pts[1].x) * 0.5,
                   (cur->pts[0].y + cur->pts[1].y) * 0.5);
    const double newLen = sLen->value();
    const double newAng = sAng->value();

    // 以中点为基点：两端点沿新方向对称分布
    const double halfLen = newLen * 0.5;
    const double rad = newAng * M_PI / 180.0;
    const double dx = std::cos(rad) * halfLen;
    const double dy = std::sin(rad) * halfLen;
    const Vec3 newStart(mid.x - dx, mid.y - dy);
    const Vec3 newEnd(mid.x + dx, mid.y + dy);

    model_->updateElementLinked(curId_, [&](Element& e) {
        e.pts[0] = newStart;
        e.pts[1] = newEnd;
    });
    QSignalBlocker b1(sX2), b2(sY2), b3(sX), b4(sY);
    sX->setValue(newStart.x);  sY->setValue(newStart.y);
    sX2->setValue(newEnd.x);   sY2->setValue(newEnd.y);
}

// 标注尺寸值被编辑 → 按尺寸驱动主开关（需求 D-③）分派：
//   开 → driveDimension 驱动源图元几何并联动传播到相连图元；
//   关 → 仅覆盖显示文本（写 text），不改动任何图元几何。
void PropertyPanel::applyDimValue() {
    if (updating_ || curId_ < 0) return;
    const Element* e = model_->element(curId_);
    if (!e || e->type != ElementType::Dimension) return;
    const double v = sDimValue->value();
    if (model_->dimensionDriven()) {
        if (!model_->driveDimension(curId_, v))
            model_->log(SketchCAD::I18n::t(QString::fromUtf8("该标注类型暂不支持驱动几何")), "warn");
    } else {
        model_->updateElementLinked(curId_, [this](Element& el) { el.text = sDimValue->text(); });
        model_->log(SketchCAD::I18n::t(QString::fromUtf8("尺寸驱动已关闭：仅更新标注显示文本 #%1")).arg(curId_));
    }
}

// 公差字段 / 单标注标准被编辑 → 写回并刷新标注文字（label 由 dim::formatTolerance 重新生成）
void PropertyPanel::applyTolerance() {
    if (updating_ || curId_ < 0) return;
    const Element* e = model_->element(curId_);
    if (!e || e->type != ElementType::Dimension) return;
    const DimensionStandard std = (DimensionStandard)cDimStd->currentData().toInt();
    model_->updateElementLinked(curId_, [this, std](Element& el) {
        el.tolUpper = sTolUp->value();
        el.tolLower = sTolLo->value();
        el.fitCode  = eFit->text().trimmed();
        el.standard = std;   // 单标注标准覆盖（全局切换时会整体重戳）
    });
}

// 多边形属性被编辑 → 以质心为固定基点，重新生成正多边形顶点
// 需求：质心基点原则 —— 多边形以几何质心为基点，修改边数/边长/半径时质心位置不变
void PropertyPanel::applyPoly() {
    if (updating_ || curId_ < 0) return;
    const Element* cur = model_->element(curId_);
    if (!cur || cur->type != ElementType::Polygon || cur->pts.size() < 3) return;

    const int n = sPolySides->value();
    if (n < 3) return;

    // 计算当前质心（修改过程中保持不变的基点）
    Vec3 centroid(0, 0, 0);
    for (const auto& p : cur->pts) { centroid.x += p.x; centroid.y += p.y; }
    centroid.x /= cur->pts.size(); centroid.y /= cur->pts.size();

    // 保留起始角度（质心到首顶点的方向），修改后多边形朝向不变
    const double startAng = std::atan2(cur->pts[0].y - centroid.y,
                                       cur->pts[0].x - centroid.x);

    // 根据 sender 判断哪个属性被修改，反算外接圆半径 R
    double R = 0;
    QObject* sender = this->sender();
    if (sender == sPolyCircRadius) {
        // 外接圆半径直接修改
        R = sPolyCircRadius->value();
    } else if (sender == sPolySideLen) {
        // 边长 → R = s / (2 * sin(π/n))
        const double s = sPolySideLen->value();
        R = s / (2.0 * std::sin(M_PI / n));
    } else if (sender == sPolyInRadius) {
        // 内接圆半径 → R = r / cos(π/n)
        const double r = sPolyInRadius->value();
        R = r / std::cos(M_PI / n);
    } else {
        // 边数改变 或 未知来源：保持原外接圆半径
        R = std::hypot(cur->pts[0].x - centroid.x, cur->pts[0].y - centroid.y);
    }

    if (R < 1e-6) return;

    // 以质心为基点，重新生成正多边形顶点
    const double step = 2.0 * M_PI / n;
    std::vector<Vec3> newPts;
    newPts.reserve(n);
    for (int i = 0; i < n; ++i) {
        const double ang = startAng + i * step;
        newPts.emplace_back(centroid.x + R * std::cos(ang),
                            centroid.y + R * std::sin(ang), 0);
    }

    model_->updateElementLinked(curId_, [&newPts](Element& e) {
        e.pts = std::move(newPts);
    });

    // 刷新派生属性显示（边长、内接圆半径、外接圆半径联动更新）
    refreshPolyDerived();
}

// 刷新多边形派生属性显示（不触发写回）
void PropertyPanel::refreshPolyDerived() {
    const Element* e = model_->element(curId_);
    if (!e || e->type != ElementType::Polygon || e->pts.size() < 3) return;

    const int n = static_cast<int>(e->pts.size());

    // 质心
    Vec3 centroid(0, 0, 0);
    for (const auto& p : e->pts) { centroid.x += p.x; centroid.y += p.y; }
    centroid.x /= n; centroid.y /= n;

    // 外接圆半径
    const double circR = std::hypot(e->pts[0].x - centroid.x, e->pts[0].y - centroid.y);
    // 边长
    const double sideLen = e->pts[0].distTo(e->pts[1]);
    // 内接圆半径
    const Vec3 edgeMid((e->pts[0].x + e->pts[1].x) * 0.5,
                       (e->pts[0].y + e->pts[1].y) * 0.5);
    const double inR = std::hypot(edgeMid.x - centroid.x, edgeMid.y - centroid.y);

    QSignalBlocker b1(sPolySides), b2(sPolySideLen), b3(sPolyInRadius), b4(sPolyCircRadius);
    sPolySides->setValue(n);
    sPolySideLen->setValue(sideLen);
    sPolyInRadius->setValue(inR);
    sPolyCircRadius->setValue(circR);
}

void PropertyPanel::onSelectionChanged(int id) { load(id); }
void PropertyPanel::onModelChanged() {
    if (curId_ >= 0 && model_->element(curId_)) load(curId_);
    else if (curId_ >= 0) { clearFields(); curId_ = -1; }
}

} // namespace SketchCAD
