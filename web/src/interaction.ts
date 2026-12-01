import type { GeometryData, GeometryElement } from './state';

export interface Point {
  x: number;
  y: number;
}

export type SnapMode = 'none' | 'grid' | 'endpoint' | 'center';

export interface InteractionState {
  activeTool: string;
  pendingPts: Point[];
  previewElements: GeometryElement[];
  snapMode: SnapMode;
  ortho: boolean;
  polar: boolean;
  selectedIds: number[];
}

export interface InteractionContext {
  geometry: GeometryData;
  scale: number;
  tolerancePx?: number;
  gridStep?: number;
}

export interface InteractionResult {
  token?: string;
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

function circleElement(center: Point, radius: number): GeometryElement {
  return {
    type: 'circle',
    points: [center],
    radius,
    x1: center.x - radius,
    y1: center.y - radius,
    x2: center.x + radius,
    y2: center.y + radius,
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
  };

  onActivate(tool: string): void {
    this.state.activeTool = tool;
    this.state.pendingPts = [];
    this.state.previewElements = [];
  }

  onCancel(): InteractionResult {
    this.state.pendingPts = [];
    this.state.previewElements = [];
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
      return this.complete();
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
    const result = this.complete();
    if (!result.token) {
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
      default: return '选择对象';
    }
  }

  private complete(): InteractionResult {
    const pts = this.state.pendingPts;
    const tool = this.state.activeTool;
    let token: string | undefined;
    if (tool === 'line' && pts.length >= 2) {
      token = `line ${pointText(pts[0])} ${pointText(pts[1])}`;
    } else if (tool === 'rect' && pts.length >= 2) {
      token = `rect ${pointText(pts[0])} ${pointText(pts[1])}`;
    } else if (tool === 'circle' && pts.length >= 2) {
      token = `circle ${pointText(pts[0])} ${fmt(distance(pts[0], pts[1]))}`;
    } else if (tool === 'arc' && pts.length >= 4) {
      token = `arc ${pointText(pts[0])} ${fmt(distance(pts[0], pts[1]))} ` +
        `${fmt(angleDeg(pts[0], pts[2]))} ${fmt(angleDeg(pts[0], pts[3]))}`;
    }
    if (!token) return {};
    this.state.pendingPts = [];
    this.state.previewElements = [];
    return { token };
  }

  private buildPreview(cursor: Point): GeometryElement[] {
    const pts = this.state.pendingPts;
    if (pts.length === 0) return [];
    const first = pts[0];
    switch (this.state.activeTool) {
      case 'line':
      case 'rect':
        return [{ type: this.state.activeTool, points: [first, cursor] }];
      case 'circle':
        return [circleElement(first, pts.length >= 2 ? distance(first, pts[1]) : distance(first, cursor))];
      case 'arc': {
        if (pts.length === 1) {
          return [{ type: 'line', points: [
            { x: first.x - 1, y: first.y }, { x: first.x + 1, y: first.y },
            { x: first.x, y: first.y - 1 }, { x: first.x, y: first.y + 1 },
          ] }];
        }
        const radius = pts.length >= 2 ? distance(first, pts[1]) : distance(first, cursor);
        if (pts.length === 2) return [circleElement(first, radius)];
        const start = angleDeg(first, pts[2]);
        const end = pts.length >= 4 ? angleDeg(first, pts[3]) : angleDeg(first, cursor);
        return [{ type: 'arc', points: arcPoints(first, radius, start, end) }];
      }
      default:
        return [];
    }
  }

  private applySnap(world: Point, context: InteractionContext): Point {
    let point: Point = { ...world };
    const tolerance = (context.tolerancePx ?? 8) / Math.max(context.scale, 1e-6);

    if (this.state.snapMode === 'endpoint' || this.state.snapMode === 'center') {
      let best: Point | null = null;
      let bestDistance = tolerance;
      for (const element of context.geometry.elements) {
        const candidates: Point[] = [];
        if (element.points) candidates.push(...element.points);
        if (typeof element.radius === 'number') {
          candidates.push({
            x: ((element.x1 ?? 0) + (element.x2 ?? 0)) / 2,
            y: ((element.y1 ?? 0) + (element.y2 ?? 0)) / 2,
          });
        }
        for (const candidate of candidates) {
          const d = distance(world, candidate);
          if (d <= bestDistance) {
            bestDistance = d;
            best = candidate;
          }
        }
      }
      if (best) return { ...best };
    }

    const gridStep = context.gridStep ?? 10;
    if (this.state.snapMode === 'grid') {
      point = {
        x: Math.round(point.x / gridStep) * gridStep,
        y: Math.round(point.y / gridStep) * gridStep,
      };
    }

    const last = this.state.pendingPts[this.state.pendingPts.length - 1];
    if (last && this.state.polar) {
      const dx = point.x - last.x;
      const dy = point.y - last.y;
      const length = Math.hypot(dx, dy);
      if (length > 1e-9) {
        const step = Math.PI / 4;
        const angle = Math.round(Math.atan2(dy, dx) / step) * step;
        point = { x: last.x + length * Math.cos(angle), y: last.y + length * Math.sin(angle) };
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
