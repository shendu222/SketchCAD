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
  aliases: string[];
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

// 与 PC 端 CommandPaletteModel::fuzzyScore 一致的模糊匹配（name/title/alias 三通道，
// 基分 100/90/80）。Web 条目可带多个别名（sync-catalog.mjs 自 PC AliasTable 同步），
// alias 通道取全部别名中的最高分（等价 PC 每个别名独立条目的语义）。
export function fuzzyScore(query: string, entry: CommandEntry): number {
  const q = query.trim().toLowerCase();
  if (q === '') return 0;
  const channels: Array<[string, number]> = [
    [entry.name.toLowerCase(), 100],
    [entry.zhName.toLowerCase(), 90],
  ];
  for (const alias of entry.aliases ?? []) channels.push([alias.toLowerCase(), 80]);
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

// 最近使用：去重置顶、超出 maxKeep 截尾（与 PC CommandPaletteModel::pushRecent 一致）。
export function pushRecent(recent: string[], name: string, maxKeep = 10): string[] {
  return [name, ...recent.filter((item) => item !== name)].slice(0, maxKeep);
}

// 与 PC 端 CommandPaletteModel::filter 一致：空查询 = 最近使用置顶 + 其余原序；
// 非空 = 得分降序、同分按原序（稳定）。
export function filterCommands(
  query: string,
  entries: CommandEntry[] = commandEntries,
  recent: string[] = [],
): CommandEntry[] {
  const q = query.trim();
  if (q === '') {
    if (recent.length === 0) return entries;
    const ordered: CommandEntry[] = [];
    const seen = new Set<string>();
    for (const name of recent) {
      const hit = entries.find((entry) => entry.name === name);
      if (hit && !seen.has(hit.name)) {
        ordered.push(hit);
        seen.add(hit.name);
      }
    }
    for (const entry of entries) {
      if (!seen.has(entry.name)) ordered.push(entry);
    }
    return ordered;
  }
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

// ===================== 快捷键：映射表由 catalog shortcut 字段动态生成 =====================
// 单一数据源：config/command_catalog.json 的 shortcut 字段（QKeySequence::toString() 形式，
// 经 sync-catalog.mjs 同步到 data/commandCatalog.json）。UI 的全局 keydown 从此表派发，
// 不在前端手工维护第二份快捷键映射。
export interface ShortcutBinding {
  label: string;   // catalog 原文，如 "Ctrl+Z"
  ctrl: boolean;
  shift: boolean;
  alt: boolean;
  key: string;     // 小写键名：'z' | 'f5' | 'escape'
  command: string; // 要执行的命令
}

// 解析 QKeySequence 形式字符串；菜单路径形式的「shortcut」（如 "绘图>标准件"）不是键盘绑定，返回 null。
export function parseShortcut(label: string): Omit<ShortcutBinding, 'label' | 'command'> | null {
  if (!label || label.includes('>')) return null;
  const parts = label.split('+').map((part) => part.trim()).filter(Boolean);
  const keyPart = parts.pop();
  if (!keyPart) return null;
  const modifiers = new Set(parts.map((part) => part.toLowerCase()));
  const key = keyPart.toLowerCase();
  return {
    ctrl: modifiers.has('ctrl') || modifiers.has('control'),
    shift: modifiers.has('shift'),
    alt: modifiers.has('alt'),
    key: key === 'esc' ? 'escape' : key,
  };
}

export function shortcutBindings(entries: CommandEntry[] = commandEntries): ShortcutBinding[] {
  const bindings: ShortcutBinding[] = [];
  for (const entry of entries) {
    if (!entry.shortcut) continue;
    const parsed = parseShortcut(entry.shortcut);
    if (parsed) bindings.push({ label: entry.shortcut, ...parsed, command: entry.name });
  }
  return bindings;
}

// 与 PC QShortcut 语义一致：修饰键全部精确匹配（任一多余/缺失都不触发）。
export function matchesShortcut(
  event: { key: string; ctrlKey: boolean; shiftKey: boolean; altKey: boolean; metaKey: boolean },
  binding: ShortcutBinding,
): boolean {
  const key = event.key.toLowerCase();
  const keyMatch = key === binding.key || (binding.key === 'escape' && key === 'esc');
  return keyMatch
    && event.ctrlKey === binding.ctrl
    && event.shiftKey === binding.shift
    && event.altKey === binding.alt
    && !event.metaKey;
}

// ===================== 右键上下文菜单：与 PC GraphicsView::showContextMenu 两上下文一致 =====================
// command = 透传给统一命令入口（M2 命令总线）的 token；local = Web 本地状态动作；两者可并存
//（如 invert = 后端命令 + 本地选择集同步，使效果在 Web 画布上立即可见）。
export interface ContextMenuItem {
  label: string;
  separatorAfter?: boolean;
  command?: string;
  local?: 'properties' | 'delete-selected' | 'select-all' | 'select-none' | 'invert-local' | 'fit' | 'grid-toggle';
}

export function contextMenuItems(selectedCount: number, gridOn = false): ContextMenuItem[] {
  if (selectedCount > 0) {
    // PC 选中上下文（GraphicsView.cpp showContextMenu）：特性 | 复制 / 删除 | 反选 / 全部不选
    return [
      { label: '特性', local: 'properties', separatorAfter: true },
      { label: '复制', command: 'copyclip' },
      { label: '删除', local: 'delete-selected', separatorAfter: true },
      { label: '反选', command: 'invert', local: 'invert-local' },
      { label: '全部不选', command: 'select_none', local: 'select-none' },
    ];
  }
  // PC 空白上下文：全选 / 粘贴 | 缩放范围 / 显示(隐藏)栅格
  return [
    { label: '全选', command: 'select_all', local: 'select-all' },
    { label: '粘贴', command: 'pasteclip', separatorAfter: true },
    { label: '缩放范围', local: 'fit' },
    { label: gridOn ? '隐藏栅格' : '显示栅格', local: 'grid-toggle' },
  ];
}
