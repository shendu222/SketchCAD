import type { TrackGuide } from './interaction';
import type {
  GeometryData,
  GeometryElement,
  PendingChange,
  PresenceState,
  RemoteCursor,
  RemoteDraft,
  RemoteSelection,
  RenderParams,
} from './state';

/**
 * WebGL 渲染状态（可观测快照）。
 * 与 PC 视图的对应关系：
 *   scale        世界单位 → NDC 的比例因子（NDC 高度 = 2）
 *   pixelsPerWorldUnit 由 scale 换算出的「每世界单位对应多少 CSS 像素」，
 *                用于把 PC 的 8px 拾取容差换算成世界单位（PC: PICK_TOL_PX / zoom）。
 */
export interface WebGLRenderState {
  offsetX: number;
  offsetY: number;
  scale: number;
  aspect: number;
  selectedIndex: number | null;
  highlightedLayerId: string | null;
  drawCallCount: number;
  elementCount: number;
  previewCount: number;
  remoteCursorCount: number;
  remoteDraftCount: number;
  // 远端选中（图元 id 集合）与本地正在绘制的临时图元数量。
  remoteSelectionCount: number;
  localDraftCount: number;
  // 待确认图层数量：每层渲染其真实 payloadJson 几何。
  layerCount: number;
}

/** 待确认图层：渲染服务端 payloadJson 中的真实几何，并按 authorClientId 分配稳定配色。 */
export interface PendingLayer {
  layerId: string;
  authorClientId: string;
  changeId: string;
  elements: GeometryElement[];
  color: [number, number, number, number];
  dashed: boolean;
}

export interface LayerInfo {
  layerId: string;
  authorClientId: string;
  color: [number, number, number, number];
  dashed: boolean;
}

export interface Point {
  x: number;
  y: number;
}

/** 一条折线（世界坐标）。closed=true 表示首尾相连。 */
export interface Polyline {
  points: Point[];
  closed: boolean;
}

export interface Bounds {
  minX: number;
  minY: number;
  maxX: number;
  maxY: number;
}

// ---- 12 类图元的渲染语义分类（与 core/render::Kind 一一对应）----
export type CadElementKind =
  | 'line' | 'circle' | 'arc' | 'rectangle' | 'polygon' | 'polyline'
  | 'spline' | 'ellipse' | 'text' | 'dimension' | 'section' | 'blockReference';

// 曲线采样段数：与服务端 core/RenderGeometry.cpp 的约定一致（圆 128、椭圆 128）。
const CIRCLE_SEGMENTS = 128;
const ELLIPSE_SEGMENTS = 128;
// 圆弧按扫掠角度自适应：每 3° 一段。
const ARC_SEGMENT_DEG = 3;
// 虚线样式（屏幕像素）：与 PC 的 cosmetic 虚线一致，缩放时保持屏幕尺寸恒定。
const DASH_PIXELS = 6;
const GAP_PIXELS = 4;
// PC 拾取容差（屏幕像素），与 GraphicsView::PICK_TOL_PX 一致。
const PICK_TOL_PX = 8;
// PC 缩放上下限（px/mm），与 GraphicsView::fitWorldRect 的 qBound(0.05, z, 500) 一致。
const MIN_ZOOM_PX_PER_MM = 0.05;
const MAX_ZOOM_PX_PER_MM = 500;

// 配色（线性 RGBA，0..1）
const INK_COLOR: [number, number, number, number] = [0.88, 0.91, 0.96, 1.0];
const PREVIEW_COLOR: [number, number, number, number] = [0.95, 0.62, 0.28, 1.0];
const LOCAL_DRAFT_COLOR: [number, number, number, number] = [0.98, 0.82, 0.35, 1.0];
const REMOTE_DRAFT_COLOR: [number, number, number, number] = [0.45, 0.95, 0.62, 1.0];
const REMOTE_CURSOR_COLOR: [number, number, number, number] = [1.0, 0.25, 0.25, 1.0];
const REMOTE_SELECTION_COLOR: [number, number, number, number] = [0.95, 0.45, 0.95, 1.0];
// 极轴/对象追踪辅助线（青蓝虚线，与 PC 的追踪引导线语义一致）。
const TRACK_GUIDE_COLOR: [number, number, number, number] = [0.35, 0.75, 1.0, 1.0];
const SELECTION_COLOR: [number, number, number, number] = [0.95, 0.92, 0.25, 1.0];
// 待确认图层悬停高亮色（仅作用于被悬停的那一层，其余图层不受影响）。
const LAYER_HIGHLIGHT_COLOR: [number, number, number, number] = [1.0, 1.0, 1.0, 1.0];

/** 将 authorClientId 映射为稳定的图层配色。不依赖于几何坐标，仅用于视觉区分。 */
export function clientHash(s: string): number {
  let h = 0;
  for (let i = 0; i < s.length; i++) {
    h = ((h << 5) - h) + s.charCodeAt(i);
    h |= 0;
  }
  return Math.abs(h);
}

/** 同一 authorClientId 恒定得到同一颜色（跨会话、跨客户端稳定）。 */
export function layerColor(authorClientId: string): [number, number, number, number] {
  const h = clientHash(authorClientId);
  const r = (h % 256) / 255;
  const g = ((h >> 8) % 256) / 255;
  const b = ((h >> 16) % 256) / 255;
  return [r, g, b, 1.0];
}

function normalize360(deg: number): number {
  const d = deg % 360;
  return d < 0 ? d + 360 : d;
}

/** a 是否落在以 start 起、扫掠 sweep 度的圆弧角范围内（与 geo::angleInSweep 同语义）。 */
function angleInSweep(a: number, start: number, sweep: number): boolean {
  const rel = normalize360(a - start);
  return sweep >= 0 ? rel <= sweep + 1e-9 : rel >= 360 + sweep - 1e-9;
}

function rotatePoint(p: Point, origin: Point, deg: number): Point {
  const rad = (deg * Math.PI) / 180;
  const c = Math.cos(rad);
  const s = Math.sin(rad);
  const dx = p.x - origin.x;
  const dy = p.y - origin.y;
  return { x: origin.x + dx * c - dy * s, y: origin.y + dx * s + dy * c };
}

function sampleCircle(center: Point, radius: number, segments = CIRCLE_SEGMENTS): Point[] {
  const out: Point[] = [];
  for (let i = 0; i < segments; i++) {
    const a = (i / segments) * Math.PI * 2;
    out.push({ x: center.x + radius * Math.cos(a), y: center.y + radius * Math.sin(a) });
  }
  return out;
}

function sampleArc(center: Point, radius: number, startDeg: number, sweepDeg: number): Point[] {
  const sweep = sweepDeg >= 0 ? sweepDeg : sweepDeg + 360;
  const segments = Math.max(2, Math.ceil(Math.abs(sweep) / ARC_SEGMENT_DEG));
  const out: Point[] = [];
  for (let i = 0; i <= segments; i++) {
    const a = ((startDeg + (sweep * i) / segments) * Math.PI) / 180;
    out.push({ x: center.x + radius * Math.cos(a), y: center.y + radius * Math.sin(a) });
  }
  return out;
}

function sampleEllipse(center: Point, rx: number, ry: number, rotationDeg: number): Point[] {
  const rad = (rotationDeg * Math.PI) / 180;
  const cosR = Math.cos(rad);
  const sinR = Math.sin(rad);
  const out: Point[] = [];
  for (let i = 0; i < ELLIPSE_SEGMENTS; i++) {
    const t = (i / ELLIPSE_SEGMENTS) * Math.PI * 2;
    const x = rx * Math.cos(t);
    const y = ry * Math.sin(t);
    out.push({ x: center.x + x * cosR - y * sinR, y: center.y + x * sinR + y * cosR });
  }
  return out;
}

function arrowPolyline(arrow: {
  tip: Point; dirDeg: number; lengthMm: number; widthMm: number;
}): Polyline {
  const rad = (arrow.dirDeg * Math.PI) / 180;
  const ux = Math.cos(rad);
  const uy = Math.sin(rad);
  const length = arrow.lengthMm > 0 ? arrow.lengthMm : 2.5;
  const halfWidth = (arrow.widthMm > 0 ? arrow.widthMm : 0.8) / 2;
  const baseX = arrow.tip.x - ux * length;
  const baseY = arrow.tip.y - uy * length;
  const nx = -uy;
  const ny = ux;
  return {
    points: [
      { x: arrow.tip.x, y: arrow.tip.y },
      { x: baseX + nx * halfWidth, y: baseY + ny * halfWidth },
      { x: baseX - nx * halfWidth, y: baseY - ny * halfWidth },
    ],
    closed: true,
  };
}

function labelFramePolyline(label: {
  origin: Point; rotationDeg: number; heightMm: number; widthMm: number;
}): Polyline {
  const hw = (label.widthMm > 0 ? label.widthMm : 1) / 2;
  const hh = (label.heightMm > 0 ? label.heightMm : 1) / 2;
  const local: Point[] = [
    { x: -hw, y: -hh },
    { x: hw, y: -hh },
    { x: hw, y: hh },
    { x: -hw, y: hh },
  ];
  return {
    points: local.map((p) => rotatePoint(p, label.origin, label.rotationDeg)),
    closed: true,
  };
}

function segmentPolylines(segs: Array<[Point, Point]>): Polyline[] {
  return segs.map(([a, b]) => ({ points: [a, b], closed: false }));
}

/**
 * 服务端渲染参数 → 折线集合（世界坐标）。
 * 这是 12 类图元「参数 → 顶点」的唯一转换点；所有语义（扫掠归一、采样、
 * 标注比例、剖面线、块展开）都已在服务端完成，前端不再推导。
 */
export function renderPolylines(params: RenderParams): Polyline[] {
  if (!params || params.valid === false) return [];
  // schemaVersion=2：服务端已经完成离散（包括圆/弧/椭圆），优先使用权威折线，
  // 前端不再自行决定采样段数。下面的参数分支保留给旧版载荷（schemaVersion=1）兼容。
  if (params.polylines && params.polylines.length > 0) {
    return params.polylines.map((poly) => ({
      points: (poly.points ?? []).map((p) => ({ x: p.x, y: p.y })),
      closed: !!poly.closed,
    }));
  }
  switch (params.kind) {
    case 'line': {
      if (!params.a || !params.b) return [];
      return [{ points: [params.a, params.b], closed: false }];
    }
    case 'circle': {
      const radius = params.radius ?? 0;
      if (!params.center || !(radius > 0)) return [];
      return [{ points: sampleCircle(params.center, radius), closed: true }];
    }
    case 'arc': {
      const radius = params.radius ?? 0;
      if (!params.center || !(radius > 0)) return [];
      return [{
        points: sampleArc(params.center, radius, params.startDeg ?? 0, params.sweepDeg ?? 0),
        closed: false,
      }];
    }
    case 'ellipse': {
      if (!params.center) return [];
      const rx = params.radiusX ?? 0;
      const ry = params.radiusY ?? 0;
      if (!(rx > 0) || !(ry > 0)) return [];
      return [{
        points: sampleEllipse(params.center, rx, ry, params.rotationDeg ?? 0),
        closed: true,
      }];
    }
    case 'rectangle':
    case 'polygon':
    case 'polyline':
    case 'spline': {
      const pts = params.points ?? [];
      if (pts.length < 2) return [];
      return [{ points: pts.map((p) => ({ x: p.x, y: p.y })), closed: !!params.closed }];
    }
    case 'text': {
      const frame = params.frame ?? [];
      if (frame.length < 3) return [];
      return [{ points: frame.map((p) => ({ x: p.x, y: p.y })), closed: true }];
    }
    case 'dimension': {
      const out: Polyline[] = [];
      out.push(...segmentPolylines(params.extLines ?? []));
      out.push(...segmentPolylines(params.dimLines ?? []));
      const arc = params.arcPoly ?? [];
      if (arc.length >= 2) out.push({ points: arc.map((p) => ({ x: p.x, y: p.y })), closed: false });
      for (const arrow of params.arrows ?? []) out.push(arrowPolyline(arrow));
      if (params.hasLabel && params.label) out.push(labelFramePolyline(params.label));
      return out;
    }
    case 'section': {
      const out: Polyline[] = [];
      const outer = params.points ?? [];
      if (outer.length >= 2) out.push({ points: outer.map((p) => ({ x: p.x, y: p.y })), closed: true });
      for (const hole of params.holes ?? []) {
        if (hole.length >= 2) out.push({ points: hole.map((p) => ({ x: p.x, y: p.y })), closed: true });
      }
      out.push(...segmentPolylines(params.hatchLines ?? []));
      return out;
    }
    case 'blockReference': {
      const out: Polyline[] = [];
      for (const child of params.children ?? []) out.push(...renderPolylines(child));
      return out;
    }
    default:
      return [];
  }
}

/**
 * 本地交互预览（橡皮筋）几何。
 * 仅用于「尚未提交」的临时图元：交互状态机已经给出圆心/半径/采样点，
 * 这里只做折线拼装，不引入任何新的几何语义推导。
 */
export function previewPolylines(element: GeometryElement): Polyline[] {
  // 交互状态机给预览元素附带与服务端同构的 render 参数 →
  // 预览与提交共用 renderPolylines，形状、段数、闭合标志完全一致。
  if (element.render) return renderPolylines(element.render);

  // 兼容尚未携带 render 的旧预览：先转成同构参数，仍走同一生成器。
  const pts = element.points ?? [];
  switch (element.type) {
    case 'line':
      if (pts.length < 2) return [];
      return renderPolylines({ kind: 'line', valid: true, a: pts[0], b: pts[1] });
    case 'rect': {
      if (pts.length < 2) return [];
      const x0 = Math.min(pts[0].x, pts[1].x);
      const x1 = Math.max(pts[0].x, pts[1].x);
      const y0 = Math.min(pts[0].y, pts[1].y);
      const y1 = Math.max(pts[0].y, pts[1].y);
      return renderPolylines({
        kind: 'rectangle', valid: true, closed: true,
        points: [
          { x: x0, y: y0 }, { x: x1, y: y0 }, { x: x1, y: y1 }, { x: x0, y: y1 },
        ],
      });
    }
    case 'circle': {
      const center = pts[0];
      const radius = element.radius ?? 0;
      if (!center || !(radius > 0)) return [];
      return renderPolylines({ kind: 'circle', valid: true, center, radius });
    }
    case 'arc':
    default:
      if (pts.length < 2) return [];
      return renderPolylines({
        kind: 'polyline', valid: true, closed: false,
        points: pts.map((p) => ({ x: p.x, y: p.y })),
      });
  }
}

/**
 * 折线集合 → 线段顶点数组（WebGL LINES）。
 * dashed=true 时按屏幕像素恒定的虚线样式切分（dashWorld 为世界单位的虚线长度）。
 */
export function segmentsFromPolylines(
  polys: Polyline[],
  dashed: boolean,
  dashWorld: number,
): number[] {
  const out: number[] = [];
  for (const poly of polys) {
    const pts = poly.closed && poly.points.length > 1
      ? [...poly.points, poly.points[0]]
      : poly.points;
    for (let i = 0; i + 1 < pts.length; i++) {
      const a = pts[i];
      const b = pts[i + 1];
      if (!dashed || !(dashWorld > 0)) {
        out.push(a.x, a.y, b.x, b.y);
        continue;
      }
      const dx = b.x - a.x;
      const dy = b.y - a.y;
      const len = Math.hypot(dx, dy);
      if (len < 1e-9) continue;
      const ux = dx / len;
      const uy = dy / len;
      let pos = 0;
      let on = true;
      let left = dashWorld;
      const gapWorld = dashWorld * (GAP_PIXELS / DASH_PIXELS);
      while (pos < len - 1e-9) {
        const step = Math.min(len - pos, left);
        if (on) {
          out.push(a.x + ux * pos, a.y + uy * pos, a.x + ux * (pos + step), a.y + uy * (pos + step));
        }
        pos += step;
        left -= step;
        if (left <= 1e-9) {
          on = !on;
          left = on ? dashWorld : gapWorld;
        }
      }
    }
  }
  return out;
}

/** 折线集合的世界包围盒。 */
export function polylinesBounds(polys: Polyline[]): Bounds | null {
  let minX = Infinity;
  let minY = Infinity;
  let maxX = -Infinity;
  let maxY = -Infinity;
  for (const poly of polys) {
    for (const p of poly.points) {
      if (p.x < minX) minX = p.x;
      if (p.y < minY) minY = p.y;
      if (p.x > maxX) maxX = p.x;
      if (p.y > maxY) maxY = p.y;
    }
  }
  if (!Number.isFinite(minX)) return null;
  return { minX, minY, maxX, maxY };
}

function distanceToSegment(px: number, py: number, a: Point, b: Point): number {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len2 = dx * dx + dy * dy;
  if (len2 < 1e-9) return Math.hypot(px - a.x, py - a.y);
  let t = ((px - a.x) * dx + (py - a.y) * dy) / len2;
  t = Math.max(0, Math.min(1, t));
  return Math.hypot(px - (a.x + t * dx), py - (a.y + t * dy));
}

/** 点到折线集合的真实几何距离（世界单位）。 */
export function distanceToPolylines(polys: Polyline[], px: number, py: number): number {
  let best = Infinity;
  for (const poly of polys) {
    const pts = poly.closed && poly.points.length > 1
      ? [...poly.points, poly.points[0]]
      : poly.points;
    for (let i = 0; i + 1 < pts.length; i++) {
      const d = distanceToSegment(px, py, pts[i], pts[i + 1]);
      if (d < best) best = d;
    }
    if (pts.length === 1) {
      const d = Math.hypot(px - pts[0].x, py - pts[0].y);
      if (d < best) best = d;
    }
  }
  return best;
}

/**
 * 点到图元真实几何的距离（世界单位）——与 PC 的 geo::distanceToElement 同语义：
 * 圆按解析式（|d-r|），圆弧按角度区间判定，其余按折线离散距离。
 */
export function distanceToRenderParams(params: RenderParams, px: number, py: number): number {
  if (!params || params.valid === false) return Infinity;
  const radius = params.radius ?? 0;
  if (params.kind === 'circle' && params.center && radius > 0) {
    return Math.abs(Math.hypot(px - params.center.x, py - params.center.y) - radius);
  }
  if (params.kind === 'arc' && params.center && radius > 0) {
    const dx = px - params.center.x;
    const dy = py - params.center.y;
    const dist = Math.hypot(dx, dy);
    const angle = normalize360((Math.atan2(dy, dx) * 180) / Math.PI);
    if (angleInSweep(angle, params.startDeg ?? 0, params.sweepDeg ?? 0)) {
      return Math.abs(dist - radius);
    }
    const start = sampleArc(params.center, radius, params.startDeg ?? 0, 0)[0];
    const end = sampleArc(params.center, radius, (params.startDeg ?? 0) + (params.sweepDeg ?? 0), 0)[0];
    return Math.min(
      Math.hypot(px - start.x, py - start.y),
      Math.hypot(px - end.x, py - end.y),
    );
  }
  return distanceToPolylines(renderPolylines(params), px, py);
}

/**
 * 只读调试入口：正式几何经渲染器同一生成器得到的 WebGL 顶点。
 * render() 绘制正式图元批次时走的就是 renderPolylines + segmentsFromPolylines，
 * 因此本函数与屏幕上实际提交的顶点完全同源，供 E2E 断言「鼠标绘制 = PC 同命令」。
 */
export function geometryVertices(geometry: GeometryData): number[] {
  const polys: Polyline[] = [];
  for (const element of geometry.elements) {
    if (!element.render) continue;
    polys.push(...renderPolylines(element.render));
  }
  return segmentsFromPolylines(polys, false, 0);
}

const VERTEX_SHADER = `
attribute vec2 a_position;
uniform vec2 u_offset;
uniform float u_scale;
uniform float u_aspect;
void main() {
  vec2 p = a_position * u_scale + u_offset;
  p.x *= u_aspect;
  gl_Position = vec4(p, 0.0, 1.0);
}
`;

const FRAGMENT_SHADER = `
precision mediump float;
uniform vec4 u_color;
void main() {
  gl_FragColor = u_color;
}
`;

export class WebGLRenderer {
  private gl: WebGLRenderingContext | null = null;
  private program: WebGLProgram | null = null;
  private buffer: WebGLBuffer | null = null;
  private positionLocation = -1;
  private offsetLocation: WebGLUniformLocation | null = null;
  private scaleLocation: WebGLUniformLocation | null = null;
  private aspectLocation: WebGLUniformLocation | null = null;
  private colorLocation: WebGLUniformLocation | null = null;
  private geometry: GeometryData = { schemaVersion: 1, engine: 'empty', deterministic: true, elements: [] };
  private layers: PendingChange[] = [];
  // 本地正在绘制的临时图元（橡皮筋预览）。
  private preview: GeometryElement[] = [];
  // 本地正在绘制、已向协同端发布的临时图元。
  private localDraft: GeometryElement[] = [];
  // 远端可见性：光标 / 选中集 / 临时图元。
  private remoteCursors: RemoteCursor[] = [];
  private remoteSelections: RemoteSelection[] = [];
  private remoteDrafts: RemoteDraft[] = [];
  private offsetX = 0;
  private offsetY = 0;
  private scale = 0.12;
  private aspect = 1;
  private selectedIndex: number | null = null;
  private selectedIndices: number[] = [];
  private highlightedLayerId: string | null = null;
  // 框选橡皮筋（NDC 坐标）；null 表示当前没有框选。
  private marquee: { x0: number; y0: number; x1: number; y1: number } | null = null;
  // 极轴/对象追踪辅助线（世界坐标）。
  private trackGuides: TrackGuide[] = [];
  private drawCallCount = 0;
  private layerCache: Record<string, LayerInfo> = {};
  // 待确认变更的 payloadJson 解析缓存（changeId → {payloadJson, elements}）。
  private payloadCache = new Map<string, { payloadJson: string; elements: GeometryElement[] }>();

  constructor(
    readonly canvas: HTMLCanvasElement,
    gl?: WebGLRenderingContext,
  ) {
    this.gl = gl ?? null;
  }

  init(): boolean {
    const gl = this.gl ?? (this.canvas.getContext('webgl') as WebGLRenderingContext | null);
    if (!gl) {
      return false;
    }
    this.gl = gl;

    const vertex = this.compileShader(gl, gl.VERTEX_SHADER, VERTEX_SHADER);
    const fragment = this.compileShader(gl, gl.FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (!vertex || !fragment) {
      return false;
    }

    const program = gl.createProgram();
    if (!program) {
      return false;
    }
    gl.attachShader(program, vertex);
    gl.attachShader(program, fragment);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
      return false;
    }

    this.program = program;
    this.buffer = gl.createBuffer();
    this.positionLocation = gl.getAttribLocation(program, 'a_position');
    this.offsetLocation = gl.getUniformLocation(program, 'u_offset');
    this.scaleLocation = gl.getUniformLocation(program, 'u_scale');
    this.aspectLocation = gl.getUniformLocation(program, 'u_aspect');
    this.colorLocation = gl.getUniformLocation(program, 'u_color');
    this.resize();
    this.render();
    return true;
  }

  private compileShader(
    gl: WebGLRenderingContext,
    type: number,
    source: string,
  ): WebGLShader | null {
    const shader = gl.createShader(type);
    if (!shader) {
      return null;
    }
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      return null;
    }
    return shader;
  }

  resize(): void {
    const ratio = Math.min(window.devicePixelRatio || 1, 2);
    const width = Math.max(1, Math.floor((this.canvas.clientWidth || 800) * ratio));
    const height = Math.max(1, Math.floor((this.canvas.clientHeight || 480) * ratio));
    if (this.canvas.width !== width || this.canvas.height !== height) {
      this.canvas.width = width;
      this.canvas.height = height;
    }
    this.aspect = height / width;
    this.gl?.viewport(0, 0, width, height);
  }

  // ---- 渲染入口 ----
  setGeometry(geometry: GeometryData): void {
    this.geometry = geometry;
    this.render();
  }

  setLayers(layers: PendingChange[]): void {
    this.layers = layers;
    this.render();
  }

  /** 本地正在绘制的临时图元（橡皮筋预览）。 */
  setPreview(elements: GeometryElement[]): void {
    this.preview = elements;
    this.render();
  }

  /** 本地正在绘制、已发布的临时图元（协同端可见）。 */
  setLocalDraft(elements: GeometryElement[]): void {
    this.localDraft = elements;
    this.render();
  }

  /** 远端光标（其它客户端的指针位置）。 */
  setRemoteCursors(cursors: RemoteCursor[]): void {
    this.remoteCursors = cursors;
    this.render();
  }

  /** 远端选中集（其它客户端选中的图元 id）。 */
  setRemoteSelections(selections: RemoteSelection[]): void {
    this.remoteSelections = selections;
    this.render();
  }

  /** 远端正在绘制的临时图元。 */
  setRemoteDrafts(drafts: RemoteDraft[]): void {
    this.remoteDrafts = drafts;
    this.render();
  }

  /** 框选橡皮筋（NDC 坐标）；传 null 清除。 */
  setMarquee(rect: { x0: number; y0: number; x1: number; y1: number } | null): void {
    this.marquee = rect;
    this.render();
  }

  /** 极轴/对象追踪辅助线（世界坐标）；由交互状态机在 onMove 时更新。 */
  setTrackGuides(guides: TrackGuide[]): void {
    this.trackGuides = guides;
    this.render();
  }

  /** 以屏幕点为锚点缩放（PC：滚轮缩放以光标为中心）。 */
  zoomAtNdc(factor: number, ndcX: number, ndcY: number): void {
    const height = this.viewportHeight();
    const minScale = (2 * MIN_ZOOM_PX_PER_MM) / height;
    const maxScale = (2 * MAX_ZOOM_PX_PER_MM) / height;
    const next = Math.max(minScale, Math.min(maxScale, this.scale * factor));
    const world = this.worldFromNdc(ndcX, ndcY);
    this.offsetX = ndcX / this.aspect - world.x * next;
    this.offsetY = ndcY - world.y * next;
    this.scale = next;
    this.render();
  }

  setPresence(presence: PresenceState): void {
    this.remoteCursors = presence.cursors ?? [];
    this.remoteSelections = presence.selections ?? [];
    this.remoteDrafts = presence.drafts ?? [];
    this.render();
  }

  // ---- 视图操作（与 PC 语义对齐）----
  pan(dx: number, dy: number): void {
    this.offsetX += dx;
    this.offsetY += dy;
    this.render();
  }

  /** 视口高度（CSS 像素）。世界单位 → CSS 像素的比例由此换算。 */
  private viewportHeight(): number {
    return this.canvas.clientHeight || this.canvas.height || 1;
  }

  /** 每世界单位对应多少 CSS 像素（PC 的 zoom 语义：px/mm）。 */
  pixelsPerWorldUnit(): number {
    return Math.max(1e-9, this.scale * this.viewportHeight() / 2);
  }

  /** 屏幕像素容差 → 世界单位（PC: worldTol() = PICK_TOL_PX / zoom）。 */
  worldTolerance(pixels = PICK_TOL_PX): number {
    return pixels / this.pixelsPerWorldUnit();
  }

  zoom(factor: number, centerX = 0, centerY = 0): void {
    const height = this.viewportHeight();
    // 与 PC GraphicsView::fitWorldRect 的 qBound(0.05, z, 500) 同限（z 单位 px/mm）。
    const minScale = (2 * MIN_ZOOM_PX_PER_MM) / height;
    const maxScale = (2 * MAX_ZOOM_PX_PER_MM) / height;
    const next = Math.max(minScale, Math.min(maxScale, this.scale * factor));
    const ratio = next / this.scale;
    this.offsetX = centerX - (centerX - this.offsetX) * ratio;
    this.offsetY = centerY - (centerY - this.offsetY) * ratio;
    this.scale = next;
    this.render();
  }

  /** NDC → 世界坐标（与 ui.ts 的 worldPoint 同一换算）。 */
  worldFromNdc(x: number, y: number): Point {
    return {
      x: (x / this.aspect - this.offsetX) / this.scale,
      y: (y - this.offsetY) / this.scale,
    };
  }

  /** 已提交图元的真实几何折线（只消费服务端 render 参数，不做前端推导）。 */
  private committedPolylines(element: GeometryElement): Polyline[] {
    if (!element.render) return [];
    return renderPolylines(element.render);
  }

  /**
   * 拾取：按真实几何距离命中，容差 = 8 屏幕像素（与 PC 一致）。
   * 返回命中图元在 geometry.elements 中的下标，未命中返回 null。
   */
  pick(x: number, y: number): number | null {
    const world = this.worldFromNdc(x, y);
    const tolerance = this.worldTolerance(PICK_TOL_PX);
    let best: number | null = null;
    let bestDistance = tolerance;
    this.geometry.elements.forEach((element, index) => {
      const params = element.render;
      if (!params) return;
      const distance = distanceToRenderParams(params, world.x, world.y);
      if (distance < bestDistance) {
        bestDistance = distance;
        best = index;
      }
    });
    return best;
  }

  /**
   * 框选：与 PC 一致按「几何包围盒与选框相交」判定（PC: r.intersects(bounds)）。
   * 传入 NDC 坐标，返回命中图元下标数组。
   */
  boxSelect(x0: number, y0: number, x1: number, y1: number): number[] {
    const a = this.worldFromNdc(x0, y0);
    const b = this.worldFromNdc(x1, y1);
    const rect = {
      minX: Math.min(a.x, b.x),
      maxX: Math.max(a.x, b.x),
      minY: Math.min(a.y, b.y),
      maxY: Math.max(a.y, b.y),
    };
    const hits: number[] = [];
    this.geometry.elements.forEach((element, index) => {
      const bounds = this.elementBounds(element);
      if (!bounds) return;
      const intersects = bounds.minX <= rect.maxX && bounds.maxX >= rect.minX
        && bounds.minY <= rect.maxY && bounds.maxY >= rect.minY;
      if (intersects) hits.push(index);
    });
    return hits;
  }

  /** 图元的世界包围盒（真实几何）。 */
  elementBounds(element: GeometryElement): Bounds | null {
    const params = element.render;
    if (!params) return null;
    // schemaVersion=2：优先使用服务端按真实几何求得的包围盒
    // （圆/椭圆用解析范围，文本含 9 点对齐与旋转展开）。
    if (params.bounds) return params.bounds;
    const radius = params.radius ?? 0;
    if (params.kind === 'circle' && params.center && radius > 0) {
      return {
        minX: params.center.x - radius,
        maxX: params.center.x + radius,
        minY: params.center.y - radius,
        maxY: params.center.y + radius,
      };
    }
    return polylinesBounds(this.committedPolylines(element));
  }

  /** 悬停高亮：只影响被指定的那一层，其余图层颜色不变。 */
  highlightLayer(layerId: string | null): void {
    this.highlightedLayerId = layerId;
    this.render();
  }

  select(index: number | null): void {
    this.selectedIndex = index;
    this.selectedIndices = index === null ? [] : [index];
    this.render();
  }

  /** 多选（框选结果）：只高亮被选中的那些图元。 */
  selectMany(indices: number[]): void {
    this.selectedIndices = [...indices];
    this.selectedIndex = indices.length > 0 ? indices[0] : null;
    this.render();
  }

  /**
   * 待确认图层的真实几何（来自 payloadJson）。
   * 按 changeId 缓存解析结果：渲染每帧都会调用，不能每次都重新 JSON.parse。
   */
  private pendingLayerElements(change: PendingChange): GeometryElement[] {
    const cached = this.payloadCache.get(change.changeId);
    if (cached && cached.payloadJson === change.payloadJson) return cached.elements;
    let elements: GeometryElement[] = [];
    try {
      const parsed = JSON.parse(change.payloadJson) as GeometryData;
      if (parsed && Array.isArray(parsed.elements)) elements = parsed.elements;
    } catch {
      // payloadJson 非法时按空图层处理，不影响其它图层渲染。
    }
    this.payloadCache.set(change.changeId, { payloadJson: change.payloadJson, elements });
    return elements;
  }

  private layerInfoFor(change: PendingChange): LayerInfo {
    const cached = this.layerCache[change.layerId];
    if (cached) return cached;
    const info: LayerInfo = {
      layerId: change.layerId,
      authorClientId: change.authorClientId,
      color: layerColor(change.authorClientId),
      dashed: true,
    };
    this.layerCache[change.layerId] = info;
    return info;
  }

  /**
   * 适配窗口：与 PC GraphicsView::fitView 对齐（margin=1.0，缩放限幅 0.05~500 px/mm），
   * 取景范围 = 正式版本图元 ∪ 待确认图层（PC 无待确认图层概念）。
   */
  fitToScreen(): void {
    const bounds = this.contentBounds();
    if (!bounds) return;
    const width = bounds.maxX - bounds.minX;
    const height = bounds.maxY - bounds.minY;
    if (width < 1e-6 || height < 1e-6) return;
    const vw = this.canvas.width || 1;
    const vh = this.canvas.height || 1;
    let z = Math.min(vw / width, vh / height);
    z = Math.max(MIN_ZOOM_PX_PER_MM, Math.min(MAX_ZOOM_PX_PER_MM, z));
    this.scale = (2 * z) / vh;
    this.offsetX = -((bounds.minX + bounds.maxX) / 2) * this.scale;
    this.offsetY = -((bounds.minY + bounds.maxY) / 2) * this.scale;
    this.render();
  }

  /** 取景范围：正式版本图元 ∪ 待确认图层。 */
  private contentBounds(): Bounds | null {
    let minX = Infinity;
    let minY = Infinity;
    let maxX = -Infinity;
    let maxY = -Infinity;
    const grow = (b: Bounds | null): void => {
      if (!b) return;
      if (b.minX < minX) minX = b.minX;
      if (b.minY < minY) minY = b.minY;
      if (b.maxX > maxX) maxX = b.maxX;
      if (b.maxY > maxY) maxY = b.maxY;
    };
    for (const element of this.geometry.elements) grow(this.elementBounds(element));
    for (const change of this.layers) {
      for (const element of this.pendingLayerElements(change)) {
        const params = element.render;
        if (!params) continue;
        grow(polylinesBounds(renderPolylines(params)));
      }
    }
    if (!Number.isFinite(minX)) return null;
    return { minX, minY, maxX, maxY };
  }

  render(): void {
    const gl = this.gl;
    if (!gl || !this.program) {
      return;
    }
    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(0.06, 0.08, 0.12, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.useProgram(this.program);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer);
    gl.enableVertexAttribArray(this.positionLocation);
    gl.vertexAttribPointer(this.positionLocation, 2, gl.FLOAT, false, 0, 0);
    gl.uniform2f(this.offsetLocation, this.offsetX, this.offsetY);
    gl.uniform1f(this.scaleLocation, this.scale);
    gl.uniform1f(this.aspectLocation, this.aspect);

    const drawBatch = (positions: number[], color: [number, number, number, number]): void => {
      if (positions.length === 0) return;
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(positions), gl.STATIC_DRAW);
      gl.uniform4f(this.colorLocation, color[0], color[1], color[2], color[3]);
      gl.drawArrays(gl.LINES, 0, positions.length / 2);
      this.drawCallCount += 1;
    };

    const dashWorld = DASH_PIXELS / this.pixelsPerWorldUnit();

    // 1) 正式版本图元：颜色统一为正文墨色（PC 的图层色由 PC 自己解析，Web 不臆造）。
    const official: Polyline[] = [];
    for (const element of this.geometry.elements) official.push(...this.committedPolylines(element));
    drawBatch(segmentsFromPolylines(official, false, dashWorld), INK_COLOR);

    // 2) 待确认图层：渲染 payloadJson 里的真实几何，按 authorClientId 稳定配色 + 虚线。
    for (const change of this.layers) {
      const info = this.layerInfoFor(change);
      const polys: Polyline[] = [];
      for (const element of this.pendingLayerElements(change)) {
        if (!element.render) continue;
        polys.push(...renderPolylines(element.render));
      }
      const highlighted = this.highlightedLayerId === change.layerId;
      const color = highlighted ? LAYER_HIGHLIGHT_COLOR : info.color;
      drawBatch(segmentsFromPolylines(polys, info.dashed, dashWorld), color);
    }

    // 3) 本地绘制临时图元（橡皮筋预览 / 已发布草稿）。
    const previewPolys: Polyline[] = [];
    for (const element of this.preview) previewPolys.push(...previewPolylines(element));
    drawBatch(segmentsFromPolylines(previewPolys, false, dashWorld), PREVIEW_COLOR);
    if (this.localDraft !== this.preview) {
      const draftPolys: Polyline[] = [];
      for (const element of this.localDraft) draftPolys.push(...previewPolylines(element));
      drawBatch(segmentsFromPolylines(draftPolys, false, dashWorld), LOCAL_DRAFT_COLOR);
    }

    // 4) 远端正在绘制的临时图元。
    const remoteDraftPolys: Polyline[] = [];
    for (const draft of this.remoteDrafts) {
      for (const element of draft.elements ?? []) remoteDraftPolys.push(...previewPolylines(element));
    }
    drawBatch(segmentsFromPolylines(remoteDraftPolys, false, dashWorld), REMOTE_DRAFT_COLOR);

    // 5) 远端选中集：按图元 id 命中的真实几何高亮。
    const remoteIds = new Set<number>();
    for (const selection of this.remoteSelections) {
      for (const id of selection.ids ?? []) remoteIds.add(id);
    }
    if (remoteIds.size > 0) {
      const remotePolys: Polyline[] = [];
      this.geometry.elements.forEach((element) => {
        const id = element.id;
        if (id === undefined || !remoteIds.has(id)) return;
        remotePolys.push(...this.committedPolylines(element));
      });
      drawBatch(segmentsFromPolylines(remotePolys, false, dashWorld), REMOTE_SELECTION_COLOR);
    }

    // 6) 远端光标（十字），尺寸按屏幕像素恒定。
    const cursorSize = 6 / this.pixelsPerWorldUnit();
    const cursorPolys: Polyline[] = [];
    for (const cursor of this.remoteCursors) {
      cursorPolys.push({
        points: [
          { x: cursor.x - cursorSize, y: cursor.y },
          { x: cursor.x + cursorSize, y: cursor.y },
        ],
        closed: false,
      });
      cursorPolys.push({
        points: [
          { x: cursor.x, y: cursor.y - cursorSize },
          { x: cursor.x, y: cursor.y + cursorSize },
        ],
        closed: false,
      });
    }
    drawBatch(segmentsFromPolylines(cursorPolys, false, dashWorld), REMOTE_CURSOR_COLOR);

    // 7) 本地选中图元：包围盒高亮（只影响被选中的那些图元）。
    for (const index of this.selectedIndices) {
      const element = this.geometry.elements[index];
      if (!element) continue;
      const bounds = this.elementBounds(element);
      if (!bounds) continue;
      const pad = 2 / this.pixelsPerWorldUnit();
      drawBatch(segmentsFromPolylines([{
        points: [
          { x: bounds.minX - pad, y: bounds.minY - pad },
          { x: bounds.maxX + pad, y: bounds.minY - pad },
          { x: bounds.maxX + pad, y: bounds.maxY + pad },
          { x: bounds.minX - pad, y: bounds.maxY + pad },
        ],
        closed: true,
      }], false, dashWorld), SELECTION_COLOR);
    }

    // 8) 极轴/追踪辅助线（世界坐标虚线，屏幕像素恒定节奏）。
    if (this.trackGuides.length > 0) {
      const guidePolys: Polyline[] = this.trackGuides.map((guide) => ({
        points: [
          guide.origin,
          {
            x: guide.origin.x + guide.dir.x * guide.length,
            y: guide.origin.y + guide.dir.y * guide.length,
          },
        ],
        closed: false,
      }));
      drawBatch(segmentsFromPolylines(guidePolys, true, dashWorld), TRACK_GUIDE_COLOR);
    }

    // 9) 框选橡皮筋（PC 语义：左键拖拽出选框）。
    if (this.marquee) {
      const a = this.worldFromNdc(this.marquee.x0, this.marquee.y0);
      const b = this.worldFromNdc(this.marquee.x1, this.marquee.y1);
      drawBatch(segmentsFromPolylines([{
        points: [
          { x: a.x, y: a.y }, { x: b.x, y: a.y },
          { x: b.x, y: b.y }, { x: a.x, y: b.y },
        ],
        closed: true,
      }], true, dashWorld), SELECTION_COLOR);
    }
  }

  snapshot(): WebGLRenderState {
    let pendingElements = 0;
    for (const change of this.layers) pendingElements += this.pendingLayerElements(change).length;
    return {
      offsetX: this.offsetX,
      offsetY: this.offsetY,
      scale: this.scale,
      aspect: this.aspect,
      selectedIndex: this.selectedIndex,
      highlightedLayerId: this.highlightedLayerId,
      drawCallCount: this.drawCallCount,
      elementCount: this.geometry.elements.length + pendingElements,
      previewCount: this.preview.length,
      remoteCursorCount: this.remoteCursors.length,
      remoteDraftCount: this.remoteDrafts.length,
      remoteSelectionCount: this.remoteSelections.length,
      localDraftCount: this.localDraft.length,
      layerCount: this.layers.length,
    };
  }
}
