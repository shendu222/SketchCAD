import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiClient, ApiError } from '../src/api';

interface Call {
  url: string;
  init: RequestInit;
}

describe('ApiClient', () => {
  let calls: Call[];

  beforeEach(() => {
    calls = [];
    vi.stubGlobal('fetch', vi.fn(async (url: string, init: RequestInit) => {
      calls.push({ url, init });
      return {
        ok: true,
        status: 200,
        json: async () => ({ status: 'ok', token: 'test-token' }),
      } as Response;
    }));
  });

  it('sends bearer token after login', async () => {
    const api = new ApiClient('http://test');
    const login = await api.login('editor', 'test-editor');
    expect(login.token).toBe('test-token');
    api.setToken(login.token);
    await api.listCommands();
    expect(calls[1].init.headers).toMatchObject({ Authorization: 'Bearer test-token' });
  });

  it('posts command payload to the unified command endpoint', async () => {
    const api = new ApiClient('http://test', 'token');
    await api.executeCommand('stdpart T形槽用螺栓 M10X100', true);
    expect(calls[0].url).toBe('http://test/v1/commands/execute');
    expect(JSON.parse(String(calls[0].init.body))).toEqual({
      command: 'stdpart T形槽用螺栓 M10X100',
      confirmed: true,
    });
  });

  it('uses OpenAPI paths for collaboration and export', async () => {
    const api = new ApiClient('http://test', 'token');
    await api.listPendingChanges('session-1');
    await api.confirmChange('session-1', 'change-1', 'client-web-a');
    await api.exportVersion('session-1', 'drawing-1', 8, 'export.dxf', 1);
    expect(calls[0].url).toBe('http://test/v1/sessions/session-1/changes');
    expect(calls[1].url).toBe('http://test/v1/sessions/session-1/changes/change-1/confirm');
    expect(calls[2].url).toBe('http://test/v1/export');
    expect(JSON.parse(String(calls[2].init.body))).toMatchObject({
      revision: 8, format: 1, destination: 'export.dxf',
    });
  });

  it('throws ApiError for backend error payloads', async () => {
    vi.stubGlobal('fetch', vi.fn(async () => ({
      ok: false,
      status: 403,
      json: async () => ({ status: 'error', error: { code: 403, message: 'FORBIDDEN' } }),
    } as Response)));
    const api = new ApiClient('http://test', 'token');
    await expect(api.executeCommand('delete all')).rejects.toBeInstanceOf(ApiError);
  });
});
