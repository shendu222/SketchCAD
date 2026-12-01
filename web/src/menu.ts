// 菜单/工具栏/命令面板的纯逻辑层。
// 数据源为 PC 单一数据源同步产物（web/src/data/*.json，由 scripts/sync-catalog.mjs 生成）：
//   - featureMenu.json  ← src/core/FeatureMenu.cpp 的 featureCatalog()
//   - commandCatalog.json ← config/command_catalog.json
// 禁止在此手工维护菜单/命令清单；准入与模糊匹配语义与 PC 端保持一致。
import commandCatalog from './data/commandCatalog.json';
import featureMenu from './data/featureMenu.json';
import type { GeometryElement } from './state';

export interface CommandEntry {
  name: string;
  zhName: string;
  category: string;
  summary: string;
  shortcut: string;
}

export interface FeatureEntry {
  id: string;
  group: string;
  title: string;
  tip: string;
}

export interface FeatureAvailability {
  enabled: boolean;
  reason: string;
}

// 准入评估输入：Web 端图纸/选择集的投影。缺失的 P2/P9 元数据按默认值处理，
// 使禁用原因与 PC 端文案一致。
export interface MenuModel {
  elements: GeometryElement[];
  selection: number[];
  bomCount?: number;
}

export const commandEntries: CommandEntry[] = commandCatalog;
export const featureEntries: FeatureEntry[] = featureMenu;

const ok = (): FeatureAvailability => ({ enabled: true, reason: '' });
const no = (reason: string): FeatureAvailability => ({ enabled: false, reason });

function elementById(model: MenuModel, id: number): GeometryElement | undefined {
  return model.elements.find((element) => element.id === id);
}

function selectionHasType(model: MenuModel, types: string[]): boolean {
  return model.selection.some((id) => {
    const element = elementById(model, id);
    return !!element && types.includes(element.type);
  });
}

function selectionTypeCount(model: MenuModel, type: string): number {
  return model.selection.reduce((count, id) => {
    const element = elementById(model, id);
    return element && element.type === type ? count + 1 : count;
  }, 0);
}

function hasFrameRect(model: MenuModel): boolean {
  return model.elements.some((element) => element.type === 'rect' && element.layerId === '图框');
}

function isClosedProfile(element: GeometryElement): boolean {
  if (element.type === 'circle' || element.type === 'rect' || element.type === 'boundary') {
    return true;
  }
  if (element.type === 'polyline' && element.points && element.points.length >= 3) {
    const first = element.points[0];
    const last = element.points[element.points.length - 1];
    return Math.abs(first.x - last.x) < 1e-9 && Math.abs(first.y - last.y) < 1e-9;
  }
  return false;
}

// 与 PC 端 evaluateFeature（src/core/FeatureMenu.cpp）逐项一致的准入评估。
export function evaluateFeature(model: MenuModel, id: string): FeatureAvailability {
  const hasSelection = model.selection.length > 0;
  switch (id) {
    case 'CenterLine':
      return hasSelection && selectionHasType(model, ['line', 'circle'])
        ? ok()
        : no('请先选中直线或圆（中心线沿直线延伸或过圆心生成）');
    case 'CenterCross':
      return hasSelection && selectionHasType(model, ['circle', 'line', 'point'])
        ? ok()
        : no('请先选中圆、直线或点（十字中心线过其中心/中点/交点）');
    case 'CircleMark':
      return hasSelection && selectionHasType(model, ['circle'])
        ? ok()
        : no('请先选中圆（圆心标记以有效圆为参考）');
    case 'CornerCenterLine':
      return selectionTypeCount(model, 'line') >= 2
        ? ok()
        : no('请先选中两条直线（角点中心线过其交点）');
    case 'PlateCenterLine':
      return hasSelection && selectionHasType(model, ['rect', 'circle'])
        ? ok()
        : no('请先选中矩形（对称板；圆按整圆十字兜底）');
    case 'FullCircleCross':
      return hasSelection && selectionHasType(model, ['circle'])
        ? ok()
        : no('请先选中整圆');
    case 'AngleCenterLine':
      return hasSelection && selectionHasType(model, ['line'])
        ? ok()
        : no('请先选中直线（角度中心线沿角两臂延伸）');
    case 'HoleCenterLine':
      return hasSelection && selectionHasType(model, ['circle'])
        ? ok()
        : no('请先选中圆（孔）');
    case 'ThroughHoleCenterLine':
      return hasSelection && selectionHasType(model, ['circle'])
        ? ok()
        : no('请先选中圆（通孔）');
    case 'TwoLinesCross':
      return selectionTypeCount(model, 'line') >= 2
        ? ok()
        : no('请先选中两条直线（交点十字线）');
    case 'Balloon':
      return hasSelection ? ok() : no('请先选中要编号的零部件图元（当前选择集为空）');
    case 'BomTable':
      return (model.bomCount ?? 0) > 0
        ? ok()
        : no('图纸尚无明细表数据（请先用「序号球标」编号生成）');
    case 'SymbolDatum':
    case 'SymbolWeld':
    case 'SymbolTaper':
    case 'SymbolCenterHole':
    case 'SymbolElevation':
    case 'SymbolRotation':
      return hasSelection
        ? ok()
        : no('请先选中图元以确定符号放置位置（锚点取其质心）');
    case 'Gear':
    case 'FastenerBolt':
    case 'FastenerNut':
    case 'FastenerWasher':
      return ok();
    case 'DirectionSymbol':
    case 'HoleProjection':
    case 'RotationProjection':
      return hasSelection ? ok() : no('请先选中图元以确定符号锚点（取其质心）');
    case 'SectionProps':
    case 'MassEstimate':
      if (model.selection.length !== 1) {
        return no('请恰好选中一个闭合轮廓（多段线/矩形/圆/边界）');
      }
      {
        const element = elementById(model, model.selection[0]);
        if (!element || !isClosedProfile(element)) {
          return no('选中图元不是闭合轮廓（多段线/矩形/圆/边界）');
        }
      }
      return ok();
    case 'BatchBom':
    case 'VariableTable':
      return ok();
    case 'SplitDrawing':
      return model.elements.length > 0 ? ok() : no('图纸为空，无可拆分内容');
    case 'PackDrawings':
      return hasFrameRect(model) ? ok() : no('图纸中未找到图框（图框层矩形），无可排布内容');
    case 'BatchSign':
      return no('图纸中未找到标题栏字段（请先「按幅面生成图框与标题栏」）');
    default:
      return no('未知功能入口（未配置准入规则）');
  }
}

// 与 PC 端 CommandPaletteModel::fuzzyScore 一致的模糊匹配（name/title 两通道；
// Web 端无 AliasTable 数据，alias 通道不参与）。
export function fuzzyScore(query: string, entry: CommandEntry): number {
  const q = query.trim().toLowerCase();
  if (q === '') return 0;
  const channels: Array<[string, number]> = [
    [entry.name.toLowerCase(), 100],
    [entry.zhName.toLowerCase(), 90],
  ];
  let best = -1;
  for (const [text, base] of channels) {
    if (!text) continue;
    let score = -1;
    if (text === q) {
      score = base * 2;
    } else if (text.startsWith(q)) {
      score = Math.round(base * 1.2);
    } else if (text.includes(q)) {
      score = base;
    } else {
      const cost = subsequenceCost(text, q);
      if (cost >= 0 && cost <= 8) score = base - cost * 5;
    }
    if (score > best) best = score;
  }
  return best;
}

function subsequenceCost(text: string, query: string): number {
  let cost = 0;
  let idx = -1;
  for (const ch of query) {
    const next = text.indexOf(ch, idx + 1);
    if (next < 0) return -1;
    cost += idx >= 0 ? next - idx - 1 : 0;
    idx = next;
  }
  return cost;
}

// 与 PC 端 CommandPaletteModel::filter 一致：空查询返回原序；非空按得分降序（稳定）。
export function filterCommands(query: string, entries: CommandEntry[] = commandEntries): CommandEntry[] {
  const q = query.trim();
  if (q === '') return entries;
  const scored = entries
    .map((entry, order) => ({ entry, order, score: fuzzyScore(q, entry) }))
    .filter((item) => item.score > 0)
    .sort((a, b) => (a.score === b.score ? a.order - b.order : b.score - a.score));
  return scored.map((item) => item.entry);
}

// 命令菜单分组：按 category 分组（命令面板/菜单树共用）。
export function commandsByCategory(): Map<string, CommandEntry[]> {
  const groups = new Map<string, CommandEntry[]>();
  for (const entry of commandEntries) {
    const list = groups.get(entry.category) ?? [];
    list.push(entry);
    groups.set(entry.category, list);
  }
  return groups;
}

// 功能菜单分组：按 group 分组（与 PC FeatureMenu 的 group 一致）。
export function featuresByGroup(): Map<string, FeatureEntry[]> {
  const groups = new Map<string, FeatureEntry[]>();
  for (const entry of featureEntries) {
    const list = groups.get(entry.group) ?? [];
    list.push(entry);
    groups.set(entry.group, list);
  }
  return groups;
}

// 功能 → 命令 token 映射：PC 端这些功能走专用处理函数（onFeatureTriggered），
// Web 端尚无对应后端命令时，映射到最接近的核心命令；未映射返回 null（前端给出明确反馈）。
export function featureCommand(id: string): string | null {
  switch (id) {
    case 'Balloon': return 'xh';
    case 'FastenerBolt': return 'stdpart 六角头螺栓 M10X100';
    case 'FastenerNut': return 'stdpart 六角螺母 M10';
    case 'FastenerWasher': return 'stdpart 平垫圈 M10';
    case 'SectionProps': return 'area';
    case 'MassEstimate': return 'massprop';
    default: return null;
  }
}
