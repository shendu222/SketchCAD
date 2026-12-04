import { API_BASE_URL } from './config';
import type {
  AuditRecord,
  PendingChange,
  PresenceState,
  SessionRole,
  VersionRecord,
} from './state';

export class ApiError extends Error {
  constructor(
    message: string,
    readonly status: number,
    readonly code: string | number,
  ) {
    super(message);
  }
}

export interface LoginResult {
  token: string;
  userId: string;
  role: string;
}

// M11：导出格式枚举，数值与 src/collab/CollabTypes.h::ExportFormat 及
// PC src/core/CadFormats.h::CadFormat 的 Json/Dxf/Dwg/Step 语义一致；
// Pdf=4 为协同导出专用（PC 打印导出语义）。
export enum ExportFormat {
  Json = 0,
  Dxf = 1,
  Dwg = 2,
  Step = 3,
  Pdf = 4,
}

// M10：SSE 事件类型（与 backend/src/CollabEventBus.h 常量对齐）
export const SSE_EVENTS = [
  'ready', 'pending', 'confirm', 'reject', 'transfer', 'version', 'export', 'presence',
] as const;
export type SseEventType = (typeof SSE_EVENTS)[number];

export interface SseHandlers {
  onEvent?: (type: SseEventType, payload: unknown) => void;
  onOpen?: (reconnected: boolean) => void;
  onError?: () => void;
}

export class ApiClient {
  constructor(
    readonly baseUrl: string = API_BASE_URL,
    private token: string = '',
  ) {}

  setToken(token: string): void {
    this.token = token;
  }

  private async request<T>(
    method: string,
    path: string,
    body?: unknown,
  ): Promise<T> {
    const headers: Record<string, string> = { 'Content-Type': 'application/json' };
    if (this.token) {
      headers.Authorization = `Bearer ${this.token}`;
    }
    const response = await fetch(`${this.baseUrl}${path}`, {
      method,
      headers,
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    const payload = await response.json();
    if (!response.ok || payload.status === 'error') {
      // collabResultObject 风格的响应把业务码直接放在顶层 code（例如
      // CONFIRMATION_REQUIRED / 3=PermissionDenied），没有嵌套 error 对象。
      // 必须保留该业务码，否则前端无法驱动危险命令二次确认。
      const error = payload.error ?? payload;
      throw new ApiError(
        error.message ?? `HTTP ${response.status}`,
        response.status,
        error.code ?? response.status,
      );
    }
    return payload as T;
  }

  health(): Promise<{ status: string; commandCount: number }> {
    return this.request('GET', '/health');
  }

  login(username: string, password: string): Promise<LoginResult> {
    return this.request('POST', '/v1/auth/login', { username, password });
  }

  listCommands(): Promise<{ count: number; commands: string[] }> {
    return this.request('GET', '/v1/commands');
  }

  executeCommand(command: string, confirmed = false): Promise<{ geometry: unknown; code?: string }> {
    return this.request('POST', '/v1/commands/execute', { command, confirmed });
  }

  // 坐标语法由后端核心 SketchModel::parsePointToWorld 解析，前端只透传字符串与基准点。
  parsePoint(text: string, baseX: number, baseY: number): Promise<{ point: { x: number; y: number } }> {
    return this.request('POST', '/v1/commands/parse-point', { text, baseX, baseY });
  }

  // resolveOnly=true 时后端只归一化 AI 三形态为命令行、不执行；
  // 前端再把命令行交给统一的 runToken 入口，保证确认流程一致。
  aiComplete(
    prompt: string,
    confirmed = false,
    resolveOnly = false,
  ): Promise<{ source: string; command: string; geometry?: unknown; message?: string }> {
    return this.request('POST', '/v1/ai/completions', { prompt, confirmed, resolveOnly });
  }

  standardPartTemplates(): Promise<{ catalogVersion: string; categoryCount: number }> {
    return this.request('GET', '/v1/stdpart/templates');
  }

  createSession(sessionId: string, drawingId: string, mainClientId: string, mainUserId: string): Promise<unknown> {
    return this.request('POST', '/v1/sessions', {
      sessionId,
      drawingId,
      mainClientId,
      mainUserId,
    });
  }

  getSession(sessionId: string): Promise<{ revision: number; mainClientId: string; mainUserId: string }> {
    return this.request('GET', `/v1/sessions/${encodeURIComponent(sessionId)}`);
  }

  getVersion(drawingId: string, revision: number): Promise<{ geometryJson: string; contentHash: string }> {
    return this.request('GET', `/v1/documents/${encodeURIComponent(drawingId)}/versions?revision=${revision}`);
  }

  saveDocument(drawingId: string, revision: number, geometryJson: string, contentHash: string): Promise<unknown> {
    return this.request('POST', '/v1/documents/save', {
      drawingId,
      revision,
      geometryJson,
      contentHash,
    });
  }

  // P9-08 历史版本（只读）与差异。
  listVersions(drawingId: string): Promise<{ count: number; versions: VersionRecord[] }> {
    return this.request('GET', `/v1/documents/${encodeURIComponent(drawingId)}/versions`);
  }

  versionDiff(drawingId: string, fromRevision: number, toRevision: number): Promise<{
    fromRevision: number; toRevision: number; identical: boolean; readOnly: boolean;
  }> {
    return this.request(
      'GET',
      `/v1/documents/${encodeURIComponent(drawingId)}/versions/${toRevision}/diff?base=${fromRevision}`,
    );
  }

  permissionMatrix(): Promise<{ matrix: Record<string, Record<string, boolean>>; userRole: string }> {
    return this.request('GET', '/v1/permissions/matrix');
  }

  sessionRole(sessionId: string, clientId: string): Promise<SessionRole> {
    return this.request(
      'GET',
      `/v1/sessions/${encodeURIComponent(sessionId)}/role?clientId=${encodeURIComponent(clientId)}`,
    );
  }

  queryAudit(sessionId: string, filters: { action?: number; actorUserId?: string; targetId?: string } = {}): Promise<{
    count: number; records: AuditRecord[];
  }> {
    const params = new URLSearchParams();
    if (filters.action !== undefined) params.set('action', String(filters.action));
    if (filters.actorUserId) params.set('actorUserId', filters.actorUserId);
    if (filters.targetId) params.set('targetId', filters.targetId);
    const query = params.toString();
    return this.request('GET', `/v1/sessions/${encodeURIComponent(sessionId)}/audit${query ? `?${query}` : ''}`);
  }

  listPendingChanges(sessionId: string): Promise<{ count: number; changes: PendingChange[] }> {
    return this.request('GET', `/v1/sessions/${encodeURIComponent(sessionId)}/changes`);
  }

  submitChange(sessionId: string, change: PendingChange): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/changes`, { change });
  }

  confirmChange(sessionId: string, changeId: string, clientId: string): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/changes/${encodeURIComponent(changeId)}/confirm`, { clientId });
  }

  rejectChange(sessionId: string, changeId: string, clientId: string): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/changes/${encodeURIComponent(changeId)}/reject`, { clientId });
  }

  transferMainClient(sessionId: string, clientId: string, newClientId: string, newUserId: string): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/main-client/transfer`, {
      clientId,
      newClientId,
      newUserId,
    });
  }

  // M11：导出格式与 src/collab/CollabTypes.h::ExportFormat / PC cadfmt::CadFormat 语义对齐。
  // 数值契约：0=Json, 1=Dxf, 2=Dwg, 3=Step, 4=Pdf。
  exportVersion(
    sessionId: string,
    drawingId: string,
    revision: number,
    destination: string,
    format: ExportFormat = ExportFormat.Json,
  ): Promise<unknown> {
    return this.request('POST', '/v1/export', {
      sessionId,
      drawingId,
      revision,
      format,
      destination,
    });
  }

  // 协同可见性契约：后端 presence 通道尚未实现，前端先固定端点与载荷形状。
  getPresence(sessionId: string): Promise<PresenceState> {
    return this.request('GET', `/v1/sessions/${encodeURIComponent(sessionId)}/presence`);
  }

  publishPresence(sessionId: string, presence: PresenceState): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/presence`, presence);
  }

  publishDraft(sessionId: string, clientId: string, elements: unknown[]): Promise<unknown> {
    return this.request('POST', `/v1/sessions/${encodeURIComponent(sessionId)}/drafts`, {
      clientId,
      elements,
    });
  }

  // M10：订阅 SSE 事件流。EventSource 原生自动重连；返回取消订阅函数。
  // token 走 query 参数（EventSource 不支持自定义 Authorization 头）；
  // 既有 HTTP API 的 Bearer 契约不变。
  subscribeEvents(sessionId: string, handlers: SseHandlers): () => void {
    const url = `${this.baseUrl}/v1/sessions/${encodeURIComponent(sessionId)}/events`
      + `?token=${encodeURIComponent(this.token)}`;
    const source = new EventSource(url);
    let openedOnce = false;
    for (const type of SSE_EVENTS) {
      source.addEventListener(type, (event) => {
        try {
          const payload = JSON.parse((event as MessageEvent<string>).data);
          handlers.onEvent?.(type, payload);
        } catch {
          // 畸形帧忽略；正式数据仍由 HTTP API 权威提供。
        }
      });
    }
    source.onopen = () => {
      handlers.onOpen?.(openedOnce);
      openedOnce = true;
    };
    source.onerror = () => handlers.onError?.();
    return () => source.close();
  }
}
