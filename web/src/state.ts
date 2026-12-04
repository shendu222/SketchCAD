import { emptyDocument } from './document';

export interface GeometryPoint {
  x: number;
  y: number;
}

// ---- 统一渲染参数（服务端 core 生成，前端只做「参数 → 顶点」转换）----
// 契约见 src/core/RenderGeometry.h：12 类图元的世界坐标语义全部在服务端解析完毕，
// 前端不再推导圆弧扫掠、样条采样、标注比例、剖面线或块引用展开。
export type RenderKind =
  | 'line' | 'circle' | 'arc' | 'rectangle' | 'polygon' | 'polyline'
  | 'spline' | 'ellipse' | 'text' | 'dimension' | 'section' | 'blockReference';

export interface RenderArrow {
  tip: GeometryPoint;
  dirDeg: number;
  lengthMm: number;
  widthMm: number;
}

export interface RenderLabel {
  text: string;
  origin: GeometryPoint;
  rotationDeg: number;
  heightMm: number;
  widthMm: number;
}

// 服务端生成的折线（已离散，圆/弧/椭圆也在此采样完毕）。
export interface RenderPolyline {
  points: GeometryPoint[];
  closed: boolean;
}

export interface RenderBounds {
  minX: number;
  minY: number;
  maxX: number;
  maxY: number;
}

export interface RenderParams {
  kind: RenderKind | string;
  valid?: boolean;
  // ---- schemaVersion=2：服务端直接产出的权威几何（优先消费）----
  polylines?: RenderPolyline[];
  labels?: RenderLabel[];
  bounds?: RenderBounds;
  // 直线
  a?: GeometryPoint;
  b?: GeometryPoint;
  // 圆 / 圆弧 / 椭圆
  center?: GeometryPoint;
  radius?: number;
  radiusX?: number;
  radiusY?: number;
  rotationDeg?: number;
  startDeg?: number;
  sweepDeg?: number;
  // 折线类（服务端已采样）
  points?: GeometryPoint[];
  closed?: boolean;
  // 剖面区域
  holes?: GeometryPoint[][];
  hatchLines?: Array<[GeometryPoint, GeometryPoint]>;
  // 尺寸标注
  extLines?: Array<[GeometryPoint, GeometryPoint]>;
  dimLines?: Array<[GeometryPoint, GeometryPoint]>;
  arcPoly?: GeometryPoint[];
  arrows?: RenderArrow[];
  hasLabel?: boolean;
  label?: RenderLabel;
  // 文本
  text?: string;
  origin?: GeometryPoint;
  heightMm?: number;
  widthMm?: number;
  frame?: GeometryPoint[];
  // 块引用展开后的子图元
  children?: RenderParams[];
}

export interface GeometryElement {
  id?: number;
  type: string;
  specification?: string;
  source?: string;
  layerId?: string;
  points?: Array<{ x: number; y: number }>;
  radius?: number;
  x1?: number; y1?: number; x2?: number; y2?: number;
  // 服务端生成的世界坐标渲染参数（12 类语义）。
  render?: RenderParams;
}

export interface GeometryData {
  schemaVersion: number;
  engine: string;
  deterministic: boolean;
  elements: GeometryElement[];
}

export interface PendingChange {
  changeId: string;
  layerId: string;
  authorUserId: string;
  authorClientId: string;
  clientId: string;
  payloadJson: string;
  contentHash: string;
  idempotencyKey: string;
  expectedRevision: number;
  status: string;
}

export interface VersionRecord {
  revision: number;
  contentHash: string;
  createdBy: string;
  geometryJson: string;
  immutable: boolean;
}

export interface AuditRecord {
  auditId: string;
  action: number;
  actorUserId: string;
  actorClientId: string;
  targetId: string;
  timestamp: string;
  detail: string;
}

export interface SessionRole {
  role: string;
  isMainClient: boolean;
  canConfirm: boolean;
  canReject: boolean;
  canTransfer: boolean;
  canSubmit: boolean;
  canSave: boolean;
  canExport: boolean;
}

export type Language = 'zh' | 'en';

export interface PendingConfirmation {
  token: string;
  source: string;
  code: string | number;
  message: string;
}

export interface RemoteCursor {
  userId: string;
  clientId: string;
  username: string;
  x: number;
  y: number;
}

export interface RemoteSelection {
  userId: string;
  clientId: string;
  ids: number[];
}

export interface RemoteDraft {
  clientId: string;
  elements: GeometryElement[];
}

export interface PresenceState {
  members: string[];
  cursors: RemoteCursor[];
  selections: RemoteSelection[];
  drafts: RemoteDraft[];
}

// M9：乐观并发冲突的可恢复提示状态；服务端返回 Conflict(4) 时填充。
// entityIds：本地待确认变更涉及的图元 id，用于显式提示"哪些图元被同时编辑"。
export interface ConflictState {
  message: string;
  changeId: string;
  fromRevision: number;
  toRevision: number;
  entityIds?: string[];
}

export interface AppState {
  token: string;
  userId: string;
  username: string;
  role: string;
  clientId: string;
  sessionId: string;
  drawingId: string;
  revision: number;
  mainClientId: string;
  mainUserId: string;
  geometry: GeometryData;
  // M6：文档模型（PC toDrawingJson 顶层键全覆盖 + 版本守卫 + 未知字段保留）
  document: import('./document').DocumentModel;
  // M6：差分化撤销栈状态（正式版本确认后禁止单方撤销）
  canUndo: boolean;
  canRedo: boolean;
  undoLocked: boolean;
  // M6：待确认图层元数据（每用户/客户端独立一层，与正式图纸分离）
  pendingLayers: import('./document').PendingLayerMeta[];
  pendingChanges: PendingChange[];
  language: Language;
  webglStatus: string;
  statusMessage: string;
  // P9-08 增强字段
  effectiveRole: string;
  sessionRole: SessionRole | null;
  versions: VersionRecord[];
  selectedVersion: VersionRecord | null;
  versionDiff: { fromRevision: number; toRevision: number; identical: boolean } | null;
  auditRecords: AuditRecord[];
  pendingConfirmation: PendingConfirmation | null;
  presence: PresenceState;
  // M10：SSE 通道状态（live = 已推送；polling = 降级轮询；reconnecting = 断线重连中）
  sseStatus: 'off' | 'connecting' | 'live' | 'reconnecting';
  lastEventAt: number;
  lastEventType: string;
  lastCommandGeometry: GeometryData | null;
  conflict: ConflictState | null;
}

const initialState: AppState = {
  token: '',
  userId: '',
  username: '',
  role: '',
  clientId: 'client-web-a',
  sessionId: '',
  drawingId: 'drawing-1',
  revision: 7,
  mainClientId: '',
  mainUserId: '',
  geometry: { schemaVersion: 1, engine: 'empty', deterministic: true, elements: [] },
  document: emptyDocument(),
  canUndo: false,
  canRedo: false,
  undoLocked: false,
  pendingLayers: [],
  pendingChanges: [],
  language: 'zh',
  webglStatus: 'pending',
  statusMessage: '',
  effectiveRole: 'readonly',
  sessionRole: null,
  versions: [],
  selectedVersion: null,
  versionDiff: null,
  auditRecords: [],
  pendingConfirmation: null,
  presence: { members: [], cursors: [], selections: [], drafts: [] },
  sseStatus: 'off',
  lastEventAt: 0,
  lastEventType: '',
  lastCommandGeometry: null,
  conflict: null,
};

export class AppStore {
  private listeners = new Set<(state: AppState) => void>();
  state: AppState = { ...initialState };

  permissionContext(): import('./permissions').PermissionContext {
    const sessionRole = this.state.sessionRole;
    const isMainClient = sessionRole ? sessionRole.isMainClient : this.isMainClient();
    return {
      role: this.state.role,
      isMainClient,
      canConfirm: sessionRole?.canConfirm,
      canReject: sessionRole?.canReject,
      canTransfer: sessionRole?.canTransfer,
      canSubmit: sessionRole?.canSubmit,
      canSave: sessionRole?.canSave,
      canExport: sessionRole?.canExport,
    };
  }

  subscribe(listener: (state: AppState) => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  patch(partial: Partial<AppState>): void {
    this.state = { ...this.state, ...partial };
    for (const listener of this.listeners) {
      listener(this.state);
    }
  }

  isMainClient(): boolean {
    return !!this.state.mainClientId && this.state.clientId === this.state.mainClientId;
  }
}
