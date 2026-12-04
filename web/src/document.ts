// Web 文档模型：与 PC src/core/SketchModel.cpp:3913-3986（toDrawingJson /
// applyDrawingJson 版本守卫）、src/core/Element.h（elementToJson 字段）、
// src/core/Layer.h（Layer 结构）对齐的序列化契约层。
// 纯逻辑：不接触 DOM / 网络 / WebGL，便于 Vitest 覆盖。
//
// 契约规则（与 PC 一致）：
//   * formatVersion=1 为源码权威版本键；schemaVersion 仅作只读别名兼容外部表达；
//   * 缺版本键 = 旧档兼容（通过）；出现且非 1 = 明确失败（绝不按当前格式强解析）；
//   * 两键同时出现且不一致 = 冲突失败；
//   * 未知字段（顶层键 / 图元字段）保留在 _unknown* 槽位，roundTrip 不静默丢弃。

// ---- 顶层键清单（PC SketchModel::toDrawingJson，L3913-3941）----
// 无条件写出的 19 个键；sheet/bom 为条件键（hasSheetSpec_ / bom 非空时才写）。
export const DOCUMENT_TOP_LEVEL_KEYS: readonly string[] = [
  'app', 'formatVersion', 'scaleRatio', 'ltscale', 'elements',
  'layers', 'blocks', 'textStyles', 'dimStyles', 'savedFilters',
  'layouts', 'currentLayout', 'units', 'limits', 'snapConfig',
  'trackConfig', 'constraints', 'params', 'properties',
];
export const DOCUMENT_OPTIONAL_KEYS: readonly string[] = ['sheet', 'bom'];

// ---- 图层（PC src/core/Layer.h:25-58 全字段；只增不改）----
export interface DocLayer {
  name: string;
  color?: string;
  lineWidth?: number;
  lineStyle?: number;
  visible?: boolean;
  locked?: boolean;
  frozen?: boolean;
  plot?: boolean;
  alpha?: number;
  code?: string;
  standardName?: string;
  _unknownFields?: Record<string, unknown>;
}

// ---- 图元（PC elementToJson 全字段，Element.cpp；枚举序列化为整数）----
export interface DocumentElement {
  id: number;
  type: string;
  pts?: Array<{ x: number; y: number; z?: number }>;
  radius?: number;
  radiusY?: number;
  startAngle?: number;
  endAngle?: number;
  name?: string;
  text?: string;
  layer?: string;
  color?: string;
  lineStyle?: number;
  lineWidth?: number;
  lineWidthAuto?: boolean;
  closed?: boolean;
  arcFlags?: number;
  rotation?: number;
  fitCode?: number;
  // 文本 / MText
  widthFactor?: number;
  textAlign?: number;
  styleName?: string;
  lineSpacing?: number;
  mtextWidth?: number;
  // 表格 / 明细表
  tableRows?: number;
  tableCols?: number;
  rowHeight?: number;
  colWidths?: number[];
  tableCells?: string[];
  // 尺寸标注
  dtype?: number;
  ctype?: number;
  dimValue?: number;
  tolUpper?: number;
  tolLower?: number;
  dimParam?: string;
  dimDriven?: boolean;
  dimLinked?: boolean;
  refA?: number;
  refB?: number;
  // 剖面 / 填充
  hatchPattern?: string;
  hatchScale?: number;
  hatchSrcIds?: number[];
  hatchAssociative?: boolean;
  hatchInvalid?: boolean;
  // 块引用 / 区域
  byBlock?: boolean;
  groupName?: string;
  // 剖切
  sectionMaterial?: string;
  sectionExempt?: boolean;
  // 样条
  splineSubType?: number;
  // 标准件
  standard?: string;
  holes?: number[];
  _unknownFields?: Record<string, unknown>;
}

// ---- 辅助状态（PC UndoDelta.h AuxState 的 Web 侧子集；Web 无 nextId/
// ---- currentDimStyle 对应状态，见工作记录 M6 ⑦）----
export interface DocumentAux {
  scale: number;
  layers: DocLayer[];
  blocks: unknown[];
  textStyles: unknown[];
  dimStyles: unknown[];
  savedFilters: unknown[];
  layouts: unknown[];
  currentLayout: string;
  units: unknown;
  limits: unknown;
  snapConfig: unknown;
  trackConfig: unknown;
  params: Record<string, number>;
}

// ---- 文档模型（PC toDrawingJson 顶层键全覆盖 + 未知键保留槽）----
export interface DocumentModel {
  app?: string;
  formatVersion?: number;
  schemaVersion?: number; // 只读别名（PC applyDrawingJson:3960）
  scaleRatio?: number;
  ltscale?: number;
  elements: DocumentElement[];
  layers: DocLayer[];
  blocks: unknown[];
  textStyles: unknown[];
  dimStyles: unknown[];
  savedFilters: unknown[];
  layouts: unknown[];
  currentLayout?: string;
  units?: unknown;
  limits?: unknown;
  snapConfig?: unknown;
  trackConfig?: unknown;
  constraints?: unknown[];
  params?: Record<string, number>;
  properties?: Record<string, unknown>;
  sheet?: unknown; // 条件键：图纸幅面规格
  bom?: unknown;   // 条件键：明细表
  _unknownTopLevel?: Record<string, unknown>;
}

/** Web 侧默认辅助状态（当前无独立 aux 编辑 UI；保持恒定，差分由元素主导）。 */
export function defaultDocumentAux(): DocumentAux {
  return {
    scale: 1,
    layers: [{ name: '0' }],
    blocks: [],
    textStyles: [],
    dimStyles: [],
    savedFilters: [],
    layouts: [],
    currentLayout: '',
    units: {},
    limits: {},
    snapConfig: {},
    trackConfig: {},
    params: {},
  };
}

// ---- 版本守卫（PC applyDrawingJson:3959-3986 同语义）----
export type DocumentValidation = { ok: true } | { ok: false; error: string };

function readVersionKey(root: Record<string, unknown>, key: string): { value: number } | { error: string } {
  if (!(key in root)) return { value: 0 };
  const raw = root[key];
  const n = typeof raw === 'number' && Number.isInteger(raw)
    ? raw
    : typeof raw === 'string' && /^\d+$/.test(raw)
      ? parseInt(raw, 10)
      : NaN;
  if (Number.isNaN(n)) {
    return { error: `草图版本字段无法识别：${key}（SketchCAD 仅支持版本 1）。` };
  }
  return { value: n };
}

export function validateDocument(doc: unknown): DocumentValidation {
  if (doc === null || typeof doc !== 'object' || Array.isArray(doc)) {
    return { ok: false, error: '不是有效的草图文件' };
  }
  const root = doc as Record<string, unknown>;
  const fmt = readVersionKey(root, 'formatVersion');
  if ('error' in fmt) return { ok: false, error: fmt.error };
  const schema = readVersionKey(root, 'schemaVersion');
  if ('error' in schema) return { ok: false, error: schema.error };
  if (fmt.value && schema.value && fmt.value !== schema.value) {
    return { ok: false, error: `草图版本字段冲突：formatVersion=${fmt.value}、schemaVersion=${schema.value}；无法确定文件版本。` };
  }
  if (fmt.value && fmt.value !== 1) {
    return { ok: false, error: `不支持的草图格式版本：formatVersion=${fmt.value}；SketchCAD 仅支持版本 1（请用兼容版本保存后再打开）。` };
  }
  if (schema.value && schema.value !== 1) {
    return { ok: false, error: `不支持的草图格式版本：schemaVersion=${schema.value}；SketchCAD 仅支持版本 1（请用兼容版本保存后再打开）。` };
  }
  return { ok: true };
}

// ---- 规范化 JSON（键排序）：元素级差分的字节比较基准（PC diffElements 思路）----
export function canonicalJson(value: unknown): string {
  if (value === null || typeof value !== 'object') return JSON.stringify(value);
  if (Array.isArray(value)) return `[${value.map(canonicalJson).join(',')}]`;
  const obj = value as Record<string, unknown>;
  return `{${Object.keys(obj).sort()
    .map((k) => `${JSON.stringify(k)}:${canonicalJson(obj[k])}`)
    .join(',')}}`;
}

// ---- 元素级差分（PC UndoDelta.h:37-90 ElementDelta 同构）----
export type ElementDelta =
  | { op: 'Added'; id: number; index: number; afterJson: string }
  | { op: 'Removed'; id: number; index: number; beforeJson: string }
  | { op: 'Modified'; id: number; index: number; beforeJson: string; afterJson: string };

function elementId(e: { id?: number }): number {
  return typeof e.id === 'number' ? e.id : 0;
}

/** before → after 的元素级差量（按 id 定位 + canonical 字节比较，与 PC 一致）。 */
export function diffElements<T extends { id?: number }>(before: T[], after: T[]): ElementDelta[] {
  const bMap = new Map<number, { e: T; index: number }>();
  before.forEach((e, index) => bMap.set(elementId(e), { e, index }));
  const aMap = new Map<number, { e: T; index: number }>();
  after.forEach((e, index) => aMap.set(elementId(e), { e, index }));

  const deltas: ElementDelta[] = [];
  for (const [id, a] of aMap) {
    const b = bMap.get(id);
    if (b && canonicalJson(b.e) !== canonicalJson(a.e)) {
      deltas.push({ op: 'Modified', id, index: a.index, beforeJson: canonicalJson(b.e), afterJson: canonicalJson(a.e) });
    }
  }
  for (const [id, b] of bMap) {
    if (!aMap.has(id)) deltas.push({ op: 'Removed', id, index: b.index, beforeJson: canonicalJson(b.e) });
  }
  for (const [id, a] of aMap) {
    if (!bMap.has(id)) deltas.push({ op: 'Added', id, index: a.index, afterJson: canonicalJson(a.e) });
  }
  return deltas;
}

/**
 * 把差量应用到 elems（forward=结果态方向，false=源态方向）。
 * 顺序与 PC applyElementDeltas 一致：先按 id 删除/替换、再按 index 插入，
 * 确保 z 序与位置与目标态一致。
 */
export function applyDeltas<T extends { id?: number }>(elems: T[], deltas: ElementDelta[], forward: boolean): T[] {
  let out = [...elems];
  for (const d of deltas) {
    if (d.op === 'Modified') {
      const obj = JSON.parse(forward ? d.afterJson : d.beforeJson) as T;
      out = out.map((e) => (elementId(e) === d.id ? obj : e));
    } else if (d.op === 'Removed' && forward) {
      out = out.filter((e) => elementId(e) !== d.id);
    } else if (d.op === 'Added' && !forward) {
      out = out.filter((e) => elementId(e) !== d.id);
    }
  }
  const inserts = deltas
    .filter((d): d is { op: 'Added'; id: number; index: number; afterJson: string }
      | { op: 'Removed'; id: number; index: number; beforeJson: string } =>
      (d.op === 'Added' && forward) || (d.op === 'Removed' && !forward))
    .sort((a, b) => a.index - b.index);
  for (const d of inserts) {
    const json = d.op === 'Added' ? d.afterJson : d.beforeJson;
    out.splice(d.index, 0, JSON.parse(json) as T);
  }
  return out;
}

// ---- 序列化契约工具 ----

/** JSON roundTrip 深拷贝：所有字段（含未知字段）原样保留，不静默丢弃。 */
export function roundTripDocument(doc: DocumentModel): DocumentModel {
  return JSON.parse(JSON.stringify(doc)) as DocumentModel;
}

/** 空图纸（formatVersion=1 骨架，默认层 "0"，与 PC 新建图纸一致）。 */
export function emptyDocument(): DocumentModel {
  return {
    app: 'SketchCAD',
    formatVersion: 1,
    scaleRatio: 1,
    ltscale: 1,
    elements: [],
    layers: [{ name: '0' }],
    blocks: [],
    textStyles: [],
    dimStyles: [],
    savedFilters: [],
    layouts: [],
    currentLayout: '',
    units: {},
    limits: {},
    snapConfig: {},
    trackConfig: {},
    constraints: [],
    params: {},
    properties: {},
  };
}

// ---- 图层隔离（PC Layer.h:17-24 语义：只遍历本层图元，天然隔离）----

/** 取某图层的全部图元（e.layer === layerName）。 */
export function elementsOnLayer(doc: Pick<DocumentModel, 'elements'>, layerName: string): DocumentElement[] {
  return doc.elements.filter((e) => e.layer === layerName);
}

/**
 * 把图元移入图层（PC assignSelectionToLayer 默认 adoptStyle=false：
 * 保留图元原有属性，仅改图层归属；不反向推送样式）。
 */
export function assignElementsToLayer(
  elements: DocumentElement[],
  ids: number[],
  layerName: string,
): DocumentElement[] {
  const idSet = new Set(ids);
  return elements.map((e) => (idSet.has(e.id) ? { ...e, layer: layerName } : e));
}

// ---- 渲染封套 → 契约图元映射（Web 后端封套字段 → PC Element 字段）----
// 封套（backend CoreEngineAdapter）：id/type/layerId/points/radius/text/name/render…
// render 参数是渲染中间物（RenderParams），不是 PC Element 字段，不回映。
interface EnvelopeElement {
  id?: number;
  type: string;
  layerId?: string;
  name?: string;
  points?: Array<{ x: number; y: number }>;
  radius?: number;
  text?: string;
}

export function envelopeToDocumentElement(env: EnvelopeElement): DocumentElement {
  const el: DocumentElement = { id: env.id ?? 0, type: env.type };
  if (env.layerId !== undefined) el.layer = env.layerId;
  if (env.name !== undefined) el.name = env.name;
  if (env.points !== undefined) el.pts = env.points.map((p) => ({ x: p.x, y: p.y }));
  if (env.radius !== undefined) el.radius = env.radius;
  if (env.text !== undefined) el.text = env.text;
  return el;
}

// 渲染封套 → 完整文档模型（PC toDrawingJson 顶层键全覆盖；formatVersion=1）。
// 封套的 render 参数是渲染中间物（RenderParams），不属于 PC Element 字段，不回映。
interface EnvelopeGeometry {
  elements: EnvelopeElement[];
}

export function buildDocumentModel(geometry: EnvelopeGeometry): DocumentModel {
  const doc = emptyDocument();
  doc.elements = (geometry.elements ?? []).map(envelopeToDocumentElement);
  return doc;
}

// ---- 待确认图层元数据（协同：每用户/客户端独立一层）----
export interface PendingLayerMeta {
  layerId: string;
  authorUserId: string;
  authorClientId: string;
  displayName: string;
  color: string;
  lineStyle: number;
  elementCount: number;
}

// 待确认层配色/线型轮换（客户端各自独立，视觉上可区分）
const PENDING_LAYER_COLORS = ['#4fc3f7', '#ba68c8', '#81c784', '#ffb74d'];

export function makePendingLayerMeta(
  clientId: string,
  userId: string,
  username: string,
  elementCount: number,
): PendingLayerMeta {
  const idx = Math.abs(hashCode(clientId)) % PENDING_LAYER_COLORS.length;
  return {
    layerId: `pending-${clientId}`,
    authorUserId: userId,
    authorClientId: clientId,
    displayName: username || clientId,
    color: PENDING_LAYER_COLORS[idx],
    lineStyle: 0, // Solid（PC LineStyle::Solid = 0）
    elementCount,
  };
}

function hashCode(s: string): number {
  let h = 0;
  for (let i = 0; i < s.length; i += 1) h = (h * 31 + s.charCodeAt(i)) | 0;
  return h;
}
