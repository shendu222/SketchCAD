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

  exportVersion(sessionId: string, drawingId: string, revision: number, destination: string): Promise<unknown> {
    return this.request('POST', '/v1/export', {
      sessionId,
      drawingId,
      revision,
      format: 0,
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
}
