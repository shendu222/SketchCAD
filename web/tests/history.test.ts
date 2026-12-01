import { describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { AppStore } from '../src/state';

describe('P9-08 history and audit API contract', () => {
  it('listVersions uses the non-revision versions endpoint', async () => {
    const fetchMock = vi.fn().mockResolvedValue({
      ok: true,
      status: 200,
      json: async () => ({
        status: 'ok',
        count: 1,
        versions: [{ revision: 7, contentHash: 'h7', createdBy: 'u-editor', geometryJson: '{}', immutable: true }],
      }),
    });
    vi.stubGlobal('fetch', fetchMock);
    const api = new ApiClient('http://localhost:18080', 'token');
    const result = await api.listVersions('drawing-1');
    expect(fetchMock.mock.calls[0][0]).toBe('http://localhost:18080/v1/documents/drawing-1/versions');
    expect(result.versions[0].immutable).toBe(true);
    vi.unstubAllGlobals();
  });

  it('versionDiff sends base revision and reads readOnly flag', async () => {
    const fetchMock = vi.fn().mockResolvedValue({
      ok: true,
      status: 200,
      json: async () => ({
        status: 'ok', fromRevision: 7, toRevision: 8, identical: false, readOnly: true,
      }),
    });
    vi.stubGlobal('fetch', fetchMock);
    const api = new ApiClient('http://localhost:18080', 'token');
    const diff = await api.versionDiff('drawing-1', 7, 8);
    expect(fetchMock.mock.calls[0][0]).toContain('/versions/8/diff?base=7');
    expect(diff.readOnly).toBe(true);
    vi.unstubAllGlobals();
  });

  it('queryAudit applies action/actor/target filters', async () => {
    const fetchMock = vi.fn().mockResolvedValue({
      ok: true, status: 200, json: async () => ({ status: 'ok', count: 0, records: [] }),
    });
    vi.stubGlobal('fetch', fetchMock);
    const api = new ApiClient('http://localhost:18080', 'token');
    await api.queryAudit('session-1', { action: 2, actorUserId: 'u-editor', targetId: 'change-1' });
    const url = fetchMock.mock.calls[0][0] as string;
    expect(url).toContain('action=2');
    expect(url).toContain('actorUserId=u-editor');
    expect(url).toContain('targetId=change-1');
    vi.unstubAllGlobals();
  });

  it('sessionRole returns server-derived effective role', async () => {
    const fetchMock = vi.fn().mockResolvedValue({
      ok: true,
      status: 200,
      json: async () => ({
        status: 'ok', role: 'main_client', isMainClient: true,
        canConfirm: true, canReject: true, canTransfer: true,
        canSubmit: true, canSave: true, canExport: true,
      }),
    });
    vi.stubGlobal('fetch', fetchMock);
    const api = new ApiClient('http://localhost:18080', 'token');
    const role = await api.sessionRole('session-1', 'client-web-a');
    expect(fetchMock.mock.calls[0][0]).toContain('/role?clientId=client-web-a');
    expect(role.canConfirm).toBe(true);
    vi.unstubAllGlobals();
  });

  it('store exposes permission context combining role and main-client identity', () => {
    const store = new AppStore();
    store.patch({ role: 'editor', mainClientId: 'client-web-a', clientId: 'client-web-a' });
    const context = store.permissionContext();
    expect(context.role).toBe('editor');
    expect(context.isMainClient).toBe(true);
    expect(context.canConfirm).toBeUndefined();
  });

  it('store consumes server sessionRole booleans for permission context', () => {
    const store = new AppStore();
    store.patch({
      role: 'editor',
      clientId: 'client-web-a',
      mainClientId: 'client-web-a',
      sessionRole: {
        role: 'main_client', isMainClient: true,
        canConfirm: true, canReject: false, canTransfer: true,
        canSubmit: true, canSave: true, canExport: true,
      },
    });
    const context = store.permissionContext();
    expect(context.isMainClient).toBe(true);
    expect(context.canConfirm).toBe(true);
    expect(context.canReject).toBe(false);
    expect(context.canTransfer).toBe(true);
  });
});
