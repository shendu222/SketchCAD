import type { GeometryData, GeometryElement } from './state';

export interface Point {
  x: number;
  y: number;
}

export type SnapMode = 'none' | 'grid' | 'endpoint' | 'center';

// 对象捕捉类型（与 src/core/Snap.h 的 SnapType 对齐的 Web 子集）。
export type SnapType =
  | 'endpoint' | 'center' | 'midpoint' | 'intersection'
  | 'perpendicular' | 'tangent' | 'quadrant' | 'nearest';

export interface SnapResult {
  type: SnapType;
  point: Point;
}

// 与 src/core/Snap.cpp 的 snapPriority 同数值：点状 > 交点 > 切/垂 > 中点 > 最近点。
export const SNAP_PRIORITY: Record<SnapType, number> = {
  quadrant: 100,
  endpoint: 95,
  center: 95,
  intersection: 90,
  tangent: 80,
  perpendicular: 80,
  midpoint: 60,
  nearest: 10,
};

/** 默认参与竞争的捕捉类型（Web 端按需求全开；PC 默认关闭中点/垂足，可经 snapTypes 收窄）。 */
export const DEFAULT_SNAP_TYPES: SnapType[] = [
  'endpoint', 'center', 'quadrant', 'intersection',
  'tangent', 'perpendicular', 'midpoint', 'nearest',
];

export const SNAP_LABELS: Record<SnapType, string> = {
  endpoint: '端点',
  center: '圆心',
  midpoint: '中点',
  intersection: '交点',
  perpendicular: '垂足',
  tangent: '切点',
  quadrant: '象限点',
  nearest: '最近点',
};

function segmentIntersection(a: Point, b: Point, c: Point, d: Point): Point | null {
  const r = { x: b.x - a.x, y: b.y - a.y };
  const s = { x: d.x - c.x, y: d.y - c.y };
  const den = r.x * s.y - r.y * s.x;
  if (Math.abs(den) < 1e-9) return null;
  const qp = { x: c.x - a.x, y: c.y - a.y };
  const t = (qp.x * s.y - qp.y * s.x) / den;
  const u = (qp.x * r.y - qp.y * r.x) / den;
  if (t < -1e-9 || t > 1 + 1e-9 || u < -1e-9 || u > 1 + 1e-9) return null;
  return { x: a.x + t * r.x, y: a.y + t * r.y };
}

function projectOnSegment(p: Point, a: Point, b: Point): Point | null {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len2 = dx * dx + dy * dy;
  if (len2 < 1e-9) return null;
  let t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
  if (t < 0 || t > 1) return null;
  return { x: a.x + t * dx, y: a.y + t * dy };
}

// 由外部点 P 向圆(C,r)作切线，返回切点（与 core tangentPointsFromPointToCircle 同公式）。
function tangentPoints(P: Point, C: Point, r: number): Point[] {
  const dx = P.x - C.x;
  const dy = P.y - C.y;
  const d = Math.hypot(dx, dy);
  if (d < r - 1e-9) return [];
  if (Math.abs(d - r) < 1e-9) return [{ ...P }];
  const base = Math.atan2(dy, dx);
  const alpha = Math.acos(r / d);
  return [base + alpha, base - alpha].map((a) => ({
    x: C.x + r * Math.cos(a),
    y: C.y + r * Math.sin(a),
  }));
}

function elementPoints(element: GeometryElement): Point[] {
  const render = element.render;
  if (render?.points && render.points.length > 0) return render.points;
  if (render?.kind === 'line' && render.a && render.b) return [render.a, render.b];
  return element.points ?? [];
}

function circleParams(element: GeometryElement): { center: Point; radius: number } | null {
  const render = element.render;
  let center: Point | undefined;
  let radius = 0;
  if (render?.center && typeof render.radius === 'number' && render.radius > 0) {
    center = render.center;
    radius = render.radius;
  } else if (element.points?.[0] && typeof element.radius === 'number' && element.radius > 0) {
    center = element.points[0];
    radius = element.radius;
  }
  return center ? { center, radius } : null;
}

function arcContains(element: GeometryElement, point: Point): boolean {
  const render = element.render;
  if (render?.kind !== 'arc' || !render.center) return true; // 圆或非弧：全部象限点有效
  const a = ((Math.atan2(point.y - render.center.y, point.x - render.center.x) * 180) / Math.PI + 360) % 360;
  let sweep = render.sweepDeg ?? 0;
  if (sweep < 0) sweep += 360;
  const rel = (a - (render.startDeg ?? 0) + 360) % 360;
  return rel <= sweep + 1e-6 || Math.abs(sweep - 360) < 1e-6;
}

// 点是否在闭合图元内部（hatch 工具取点用：圆按解析式，多边形按射线法）。
function elementContains(element: GeometryElement, p: Point): boolean {
  const r = element.render;
  if (!r) return false;
  if (r.kind === 'circle' && r.center && (r.radius ?? 0) > 0) {
    return Math.hypot(p.x - r.center.x, p.y - r.center.y) <= r.radius!;
  }
  const pts = r.points ?? element.points ?? [];
  if (pts.length < 3) return false;
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const a = pts[i];
    const b = pts[j];
    if ((a.y > p.y) !== (b.y > p.y)
      && p.x < ((b.x - a.x) * (p.y - a.y)) / (b.y - a.y) + a.x) inside = !inside;
  }
  return inside;
}

export interface GripHandle {
  /** core 的 setElementHandle 索引；-1 表示质心/中点手柄（整体平移）。 */
  index: number;
  kind: 'endpoint' | 'midpoint' | 'center' | 'radius';
  point: Point;
}

function pointAt(center: Point, radius: number, deg: number): Point {
  const rad = (deg * Math.PI) / 180;
  return { x: center.x + radius * Math.cos(rad), y: center.y + radius * Math.sin(rad) };
}

/**
 * 与 core/Geometry.h 的 elementHandles 同构的 Web 手柄集合，另加中点/中心手柄（-1）。
 * 索引直接用于 `grip <id> <index> <x,y>` 命令，保证拖拽为单次原子提交。
 */
export function gripHandles(element: GeometryElement): GripHandle[] {
  const r = element.render;
  if (!r || r.valid === false) return [];
  const pts = r.points ?? element.points ?? [];
  switch (r.kind) {
    case 'line': {
      if (!r.a || !r.b) return [];
      return [
        { index: 0, kind: 'endpoint', point: r.a },
        { index: 1, kind: 'endpoint', point: r.b },
        { index: -1, kind: 'midpoint', point: { x: (r.a.x + r.b.x) / 2, y: (r.a.y + r.b.y) / 2 } },
      ];
    }
    case 'rectangle': {
      if (pts.length < 4) return [];
      const handles: GripHandle[] = pts.map((p, i) => ({ index: i, kind: 'endpoint', point: p }));
      const cx = pts.reduce((s, p) => s + p.x, 0) / pts.length;
      const cy = pts.reduce((s, p) => s + p.y, 0) / pts.length;
      handles.push({ index: -1, kind: 'midpoint', point: { x: cx, y: cy } });
      return handles;
    }
    case 'circle': {
      const radius = r.radius ?? 0;
      if (!r.center || !(radius > 0)) return [];
      return [
        { index: 0, kind: 'center', point: r.center },
        { index: 1, kind: 'radius', point: pointAt(r.center, radius, 0) },
      ];
    }
    case 'arc': {
      const radius = r.radius ?? 0;
      if (!r.center || !(radius > 0)) return [];
      return [
        { index: 0, kind: 'center', point: r.center },
        { index: 1, kind: 'endpoint', point: pointAt(r.center, radius, r.startDeg ?? 0) },
        {
          index: 2,
          kind: 'endpoint',
          point: pointAt(r.center, radius, (r.startDeg ?? 0) + (r.sweepDeg ?? 0)),
        },
      ];
    }
    case 'polygon':
    case 'polyline':
    case 'spline':
      return pts.map((p, i) => ({ index: i, kind: 'endpoint', point: p }));
    default:
      return pts.map((p, i) => ({ index: i, kind: 'endpoint', point: p }));
  }
}

/**
 * 按 PC 的「优先级 + 距离」规则在容差内寻找最佳捕捉点。
 * snapMode !== 'none' 时启用全部 8 类捕捉；无命中返回 null（自由点）。
 */
export function findSnap(
  world: Point,
  elements: GeometryElement[],
  tol: number,
  otherEnd?: Point | null,
  types: SnapType[] = DEFAULT_SNAP_TYPES,
): SnapResult | null {
  const hits: Array<{ type: SnapType; point: Point; dist: number }> = [];
  const add = (type: SnapType, p: Point): void => {
    if (!types.includes(type)) return;
    const d = distance(world, p);
    if (d <= tol) hits.push({ type, point: p, dist: d });
  };

  const segments: Array<[Point, Point]> = [];
  for (const element of elements) {
    const pts = elementPoints(element);
    for (let i = 0; i + 1 < pts.length; ++i) {
      segments.push([pts[i], pts[i + 1]]);
      add('endpoint', pts[i]);
      add('endpoint', pts[i + 1]);
      add('midpoint', { x: (pts[i].x + pts[i + 1].x) / 2, y: (pts[i].y + pts[i + 1].y) / 2 });
    }
    const circle = circleParams(element);
    if (circle) {
      add('center', circle.center);
      for (const [dx, dy] of [[1, 0], [0, 1], [-1, 0], [0, -1]]) {
        const q = { x: circle.center.x + dx * circle.radius, y: circle.center.y + dy * circle.radius };
        if (arcContains(element, q)) add('quadrant', q);
      }
      if (otherEnd) for (const t of tangentPoints(otherEnd, circle.center, circle.radius)) add('tangent', t);
    }
    if (pts.length >= 2) {
      const foot = projectOnSegment(world, pts[0], pts[pts.length - 1]);
      if (foot) add('perpendicular', foot);
    }
  }
  // 线段 × 线段交点（跨图元）。
  for (let i = 0; i < segments.length; ++i) {
    for (let j = i + 1; j < segments.length; ++j) {
      const hit = segmentIntersection(segments[i][0], segments[i][1], segments[j][0], segments[j][1]);
      if (hit) add('intersection', hit);
    }
  }
  // 最近点兜底（投影到各线段）。
  let nearest: Point | null = null;
  let nearestDist = tol;
  for (const [a, b] of segments) {
    const foot = projectOnSegment(world, a, b);
    if (!foot) continue;
    const d = distance(world, foot);
    if (d < nearestDist) { nearestDist = d; nearest = foot; }
  }
  if (nearest) add('nearest', nearest);

  if (hits.length === 0) return null;
  hits.sort((a, b) => SNAP_PRIORITY[b.type] - SNAP_PRIORITY[a.type] || a.dist - b.dist);
  return { type: hits[0].type, point: hits[0].point };
}

// 极轴追踪辅助线（世界坐标），由 WebGL 以虚线批次绘制。
export interface TrackGuide {
  origin: Point;
  dir: Point;   // 单位方向
  length: number;
}

export interface InteractionState {
  activeTool: string;
  pendingPts: Point[];
  previewElements: GeometryElement[];
  snapMode: SnapMode;
  ortho: boolean;
  polar: boolean;
  selectedIds: number[];
  /** 当前命中的对象捕捉类型（供 UI 提示）；null 表示自由点。 */
  snapResult: SnapResult | null;
  /** 当前极轴/追踪辅助线。 */
  trackGuides: TrackGuide[];
}

export interface InteractionContext {
  geometry: GeometryData;
  scale: number;
  tolerancePx?: number;
  /**
   * 世界单位容差。与 PC 的 worldTol()（= PICK_TOL_PX / zoom）同源：
   * 由渲染器按当前缩放换算后传入，避免前端用「像素 ÷ scale」的近似换算。
   */
  toleranceWorld?: number;
  gridStep?: number;
  /** 参与竞争的捕捉类型；缺省为全部 8 类。 */
  snapTypes?: SnapType[];
  /** 极轴增量角（度），与 PC TrackConfig.polarIncrement 缺省 90 一致。 */
  polarIncrement?: number;
}

export interface InteractionResult {
  token?: string;
  /** 需按序提交的多条命令（如 hatch 先选中闭合边界再生成填充）。 */
  tokens?: string[];
  cancel?: boolean;
}

export interface PointJson {
  x: number;
  y: number;
}

const fmt = (value: number): string => value.toFixed(3);
const pointText = (p: Point): string => `${fmt(p.x)},${fmt(p.y)}`;
const distance = (a: Point, b: Point): number => Math.hypot(b.x - a.x, b.y - a.y);
const angleDeg = (center: Point, p: Point): number =>
  (Math.atan2(p.y - center.y, p.x - center.x) * 180) / Math.PI;

// 预览元素携带与服务端同构的 render 参数：预览与提交因此共用 webgl.ts 的
// renderPolylines 生成器，不再出现「预览一套形状、提交后另一套形状」的分叉。
function rectCorners(a: Point, b: Point): Point[] {
  const x0 = Math.min(a.x, b.x);
  const x1 = Math.max(a.x, b.x);
  const y0 = Math.min(a.y, b.y);
  const y1 = Math.max(a.y, b.y);
  return [{ x: x0, y: y0 }, { x: x1, y: y0 }, { x: x1, y: y1 }, { x: x0, y: y1 }];
}

// 与 core 的 geo::arcSweepDeg 同语义：end<start 表示跨 0° 回绕；重合视为整圆预览。
function arcSweep(start: number, end: number): number {
  let sweep = end - start;
  if (Math.abs(sweep) < 1e-9) return 360;
  if (sweep < 0) sweep += 360;
  return sweep;
}

function circleElement(center: Point, radius: number): GeometryElement {
  return {
    type: 'circle',
    points: [center],
    radius,
    x1: center.x - radius,
    y1: center.y - radius,
    x2: center.x + radius,
    y2: center.y + radius,
    render: { kind: 'circle', valid: true, center, radius },
  };
}

function arcPoints(center: Point, radius: number, start: number, end: number): Point[] {
  const points: Point[] = [];
  let sweep = end - start;
  if (Math.abs(sweep) < 1e-9) sweep = 360;
  const segments = 24;
  for (let i = 0; i <= segments; ++i) {
    const angle = ((start + (sweep * i) / segments) * Math.PI) / 180;
    points.push({
      x: center.x + radius * Math.cos(angle),
      y: center.y + radius * Math.sin(angle),
    });
  }
  return points;
}

/**
 * 与 src/core/InteractionStateContract.h 对齐的平台无关交互状态机。
 * 只处理状态与 token 生成，不接触 DOM、WebGL 或网络。
 */
export class InteractionMachine {
  state: InteractionState = {
    activeTool: 'select',
    pendingPts: [],
    previewElements: [],
    snapMode: 'none',
    ortho: false,
    polar: false,
    selectedIds: [],
    snapResult: null,
    trackGuides: [],
  };

  onActivate(tool: string): void {
    this.state.activeTool = tool;
    this.state.pendingPts = [];
    this.state.previewElements = [];
    this.state.snapResult = null;
    this.state.trackGuides = [];
  }

  onCancel(): InteractionResult {
    this.state.pendingPts = [];
    this.state.previewElements = [];
    this.state.snapResult = null;
    this.state.trackGuides = [];
    return { cancel: true };
  }

  onOption(raw: string): InteractionResult {
    const key = raw.trim().toUpperCase();
    if (key === 'F8') {
      this.state.ortho = !this.state.ortho;
      return {};
    }
    if (key === 'F9') {
      this.state.snapMode = this.state.snapMode === 'grid' ? 'none' : 'grid';
      return {};
    }
    if (key === 'P' || key === 'POLAR') {
      this.state.polar = !this.state.polar;
      return {};
    }
    if (key === 'OSNAP' || key === 'ENDPOINT') {
      this.state.snapMode = this.state.snapMode === 'endpoint' ? 'none' : 'endpoint';
      return {};
    }
    if (key === 'ESC') return this.onCancel();
    if (key === 'ENTER' && this.state.pendingPts.length >= 2) {
      return this.complete(true);
    }
    return {};
  }

  onPress(world: Point, context: InteractionContext): InteractionResult {
    return this.onPoint(world, context);
  }

  onMove(world: Point, context: InteractionContext): InteractionResult {
    const cursor = this.applySnap(world, context);
    this.state.previewElements = this.buildPreview(cursor);
    return {};
  }

  onRelease(_world: Point, _context: InteractionContext): InteractionResult {
    // 拖拽类夹点编辑的结算入口；当前最小闭环只使用 onPress/onPoint。
    return {};
  }

  onPoint(world: Point, context: InteractionContext): InteractionResult {
    if (this.state.activeTool === 'select') {
      return {};
    }
    const point = this.applySnap(world, context);
    this.state.pendingPts.push(point);
    // hatch 取点：记录点击所在的闭合图元 id，complete() 先选中边界再生成填充。
    if (this.state.activeTool === 'hatch' && this.state.pendingPts.length === 1) {
      const hit = context.geometry.elements.find((element) => elementContains(element, point));
      this.state.selectedIds = hit && hit.id !== undefined ? [hit.id] : [];
    }
    const result = this.complete();
    if (!result.token && !result.tokens) {
      this.state.previewElements = this.buildPreview(point);
    }
    return result;
  }

  prompt(): string {
    const count = this.state.pendingPts.length;
    switch (this.state.activeTool) {
      case 'line': return count === 0 ? '指定第一点' : '指定下一点或 Enter 结束';
      case 'rect': return count === 0 ? '指定矩形角点' : '指定另一角点';
      case 'circle': return count === 0 ? '指定圆心' : '指定半径点';
      case 'arc': return ['指定圆心', '指定半径点', '指定起始角点', '指定终止角点'][count] ?? '';
      case 'ellipse': return ['指定椭圆中心', '指定长半轴端点', '指定短半轴端点'][count] ?? '';
      case 'spline': return count === 0 ? '指定样条起点' : '指定下一点或 Enter 结束';
      case 'hatch': return count === 0 ? '点击闭合区域内部' : '';
      case 'dim': return ['指定标注第一点', '指定标注第二点', '指定尺寸线位置'][count] ?? '';
      default: return '选择对象';
    }
  }

  private complete(force = false): InteractionResult {
    const pts = this.state.pendingPts;
    const tool = this.state.activeTool;
    let token: string | undefined;
    let tokens: string[] | undefined;
    if (tool === 'line' && pts.length >= 2) {
      token = `line ${pointText(pts[0])} ${pointText(pts[1])}`;
    } else if (tool === 'rect' && pts.length >= 2) {
      token = `rect ${pointText(pts[0])} ${pointText(pts[1])}`;
    } else if (tool === 'circle' && pts.length >= 2) {
      token = `circle ${pointText(pts[0])} ${fmt(distance(pts[0], pts[1]))}`;
    } else if (tool === 'arc' && pts.length >= 4) {
      token = `arc ${pointText(pts[0])} ${fmt(distance(pts[0], pts[1]))} ` +
        `${fmt(angleDeg(pts[0], pts[2]))} ${fmt(angleDeg(pts[0], pts[3]))}`;
    } else if (tool === 'ellipse' && pts.length >= 3) {
      const a = distance(pts[0], pts[1]);
      const b = distance(pts[0], pts[2]);
      if (a > 1e-6 && b > 1e-6) token = `ellipse ${pointText(pts[0])} ${fmt(a)} ${fmt(b)}`;
    } else if (tool === 'spline' && force && pts.length >= 2) {
      // 样条是多点工具：取点阶段只更新预览，Enter/双击才结算 token。
      token = `spline ${pts.map(pointText).join(' ')}`;
    } else if (tool === 'hatch' && pts.length >= 1 && this.state.selectedIds.length > 0) {
      // hatch 命令读取当前选择集，需先选中闭合边界再一次提交。
      tokens = [`select_entity ${this.state.selectedIds[0]}`, 'hatch'];
    } else if (tool === 'dim' && pts.length >= 3) {
      token = `dim linear ${pointText(pts[0])} ${pointText(pts[1])} ${pointText(pts[2])}`;
    }
    if (!token && !tokens) return {};
    this.state.pendingPts = [];
    this.state.previewElements = [];
    return token ? { token } : { tokens };
  }

  private buildPreview(cursor: Point): GeometryElement[] {
    const pts = this.state.pendingPts;
    if (pts.length === 0) return [];
    const first = pts[0];
    switch (this.state.activeTool) {
      case 'line':
        return [{
          type: 'line',
          points: [first, cursor],
          render: { kind: 'line', valid: true, a: first, b: cursor },
        }];
      case 'rect':
        return [{
          type: 'rect',
          points: [first, cursor],
          render: {
            kind: 'rectangle', valid: true, closed: true, points: rectCorners(first, cursor),
          },
        }];
      case 'circle':
        return [circleElement(first, pts.length >= 2 ? distance(first, pts[1]) : distance(first, cursor))];
      case 'arc': {
        if (pts.length === 1) {
          // 半径十字：两条独立线段，用权威 polylines 字段表达。
          return [{
            type: 'line',
            points: [
              { x: first.x - 1, y: first.y }, { x: first.x + 1, y: first.y },
              { x: first.x, y: first.y - 1 }, { x: first.x, y: first.y + 1 },
            ],
            render: {
              kind: 'line', valid: true,
              polylines: [
                { points: [{ x: first.x - 1, y: first.y }, { x: first.x + 1, y: first.y }], closed: false },
                { points: [{ x: first.x, y: first.y - 1 }, { x: first.x, y: first.y + 1 }], closed: false },
              ],
            },
          }];
        }
        const radius = pts.length >= 2 ? distance(first, pts[1]) : distance(first, cursor);
        if (pts.length === 2) return [circleElement(first, radius)];
        const start = angleDeg(first, pts[2]);
        const end = pts.length >= 4 ? angleDeg(first, pts[3]) : angleDeg(first, cursor);
        return [{
          type: 'arc',
          points: arcPoints(first, radius, start, end),
          render: {
            kind: 'arc', valid: true, center: first, radius,
            startDeg: start, sweepDeg: arcSweep(start, end),
          },
        }];
      }
      case 'ellipse': {
        if (pts.length === 1) {
          return [{
            type: 'line',
            points: [first, cursor],
            render: { kind: 'line', valid: true, a: first, b: cursor },
          }];
        }
        const rx = distance(first, pts[1]);
        const ry = pts.length >= 3 ? distance(first, pts[2]) : distance(first, cursor);
        if (!(rx > 0) || !(ry > 0)) return [];
        return [{
          type: 'ellipse',
          points: [first],
          radius: rx,
          render: {
            kind: 'ellipse', valid: true, center: first,
            radiusX: rx, radiusY: ry, rotationDeg: 0,
          },
        }];
      }
      case 'spline': {
        const chain = [...pts, cursor];
        return [{
          type: 'spline',
          points: chain,
          render: { kind: 'spline', valid: true, closed: false, points: chain },
        }];
      }
      case 'dim': {
        if (pts.length === 1) {
          return [{
            type: 'line',
            points: [first, cursor],
            render: { kind: 'line', valid: true, a: first, b: cursor },
          }];
        }
        const measure = pts[0];
        const end = pts[1];
        return [{
          type: 'dimension',
          points: [measure, end, cursor],
          render: {
            kind: 'dimension', valid: true,
            extLines: [[measure, cursor], [end, cursor]],
            dimLines: [[cursor, cursor]],
          },
        }];
      }
      case 'hatch':
        // hatch 取点即提交（先选中闭合边界再生成填充），无中间预览阶段。
        return [];
      default:
        return [];
    }
  }

  private applySnap(world: Point, context: InteractionContext): Point {
    let point: Point = { ...world };
    const tolerance = context.toleranceWorld
      ?? (context.tolerancePx ?? 8) / Math.max(context.scale, 1e-6);

    this.state.snapResult = null;
    if (this.state.snapMode !== 'none' && this.state.snapMode !== 'grid') {
      const otherEnd = this.state.pendingPts[this.state.pendingPts.length - 1] ?? null;
      const hit = findSnap(
        world, context.geometry.elements, tolerance, otherEnd, context.snapTypes,
      );
      if (hit) {
        this.state.snapResult = hit;
        return { ...hit.point };
      }
    }

    const gridStep = context.gridStep ?? 10;
    if (this.state.snapMode === 'grid') {
      point = {
        x: Math.round(point.x / gridStep) * gridStep,
        y: Math.round(point.y / gridStep) * gridStep,
      };
    }

    const last = this.state.pendingPts[this.state.pendingPts.length - 1];
    // 极轴追踪：相对上一段方向继承基准角（与 PC TrackConfig.polarRelative=true 一致），
    // 按 polarIncrement 生成射线；正交开启时极轴让位（PC 的落点优先级）。
    this.state.trackGuides = [];
    if (last && this.state.polar && !this.state.ortho) {
      const pts = this.state.pendingPts;
      let baseDeg = 0;
      if (pts.length >= 2) {
        const prev = pts[pts.length - 2];
        baseDeg = (Math.atan2(last.y - prev.y, last.x - prev.x) * 180) / Math.PI;
      }
      const increment = context.polarIncrement ?? 90;
      let best: { point: Point; dir: Point; perp: number; length: number } | null = null;
      for (let n = 0; n < Math.ceil(360 / increment); ++n) {
        const rad = ((baseDeg + n * increment) * Math.PI) / 180;
        const ux = Math.cos(rad);
        const uy = Math.sin(rad);
        const dx = point.x - last.x;
        const dy = point.y - last.y;
        const proj = dx * ux + dy * uy;
        if (proj <= 1e-9) continue;
        const perp = Math.abs(dx * uy - dy * ux);
        if (perp > tolerance) continue;
        if (!best || perp < best.perp) {
          best = {
            point: { x: last.x + ux * proj, y: last.y + uy * proj },
            dir: { x: ux, y: uy },
            perp,
            length: proj,
          };
        }
      }
      if (best) {
        point = best.point;
        this.state.trackGuides = [{
          origin: { ...last }, dir: best.dir, length: Math.max(best.length, tolerance),
        }];
      }
    }
    if (last && this.state.ortho) {
      const dx = point.x - last.x;
      const dy = point.y - last.y;
      point = Math.abs(dx) >= Math.abs(dy)
        ? { x: point.x, y: last.y }
        : { x: last.x, y: point.y };
    }
    return point;
  }
}
