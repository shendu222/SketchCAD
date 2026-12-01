export interface GeometryElement {
  id?: number;
  type: string;
  specification?: string;
  source?: string;
  layerId?: string;
  points?: Array<{ x: number; y: number }>;
  radius?: number;
  x1?: number; y1?: number; x2?: number; y2?: number;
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
export interface ConflictState {
  message: string;
  changeId: string;
  fromRevision: number;
  toRevision: number;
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
