import { describe, expect, it, vi } from 'vitest';
import { ApiClient, SSE_EVENTS, type SseEventType } from '../src/api';

// M10：SSE 通道契约与 presence 端点测试（不依赖真实网络）。
describe('M10 SSE event contract', () => {
  it('declares all six write events plus ready and presence', () => {
    expect(SSE_EVENTS).toEqual([
      'ready', 'pending', 'confirm', 'reject', 'transfer', 'version', 'export', 'presence',
    ]);
  });

  it('opens an EventSource with token in query and dispatches typed events', () => {
    const listeners = new Map<string, (event: { data: string }) => void>();
    let openedUrl = '';
    let closeCalled = false;
    class FakeEventSource {
      onopen: (() => void) | null = null;
      onerror: (() => void) | null = null;
      constructor(url: string) { openedUrl = url; }
      addEventListener(type: string, fn: (event: { data: string }) => void) {
        listeners.set(type, fn);
      }
      close() { closeCalled = true; }
    }
    vi.stubGlobal('EventSource', FakeEventSource);

    const api = new ApiClient('http://localhost:18080', 'test-token');
    const seen: Array<[SseEventType, unknown]> = [];
    let openCount = 0;
    const unsubscribe = api.subscribeEvents('session-m10', {
      onEvent: (type, payload) => seen.push([type, payload]),
      onOpen: () => { openCount += 1; },
    });

    expect(openedUrl).toContain('/v1/sessions/session-m10/events?token=test-token');
    listeners.get('pending')?.({ data: '{"changeId":"c-1"}' });
    expect(seen).toEqual([['pending', { changeId: 'c-1' }]]);
    // 畸形帧不抛异常
    listeners.get('confirm')?.({ data: 'not-json' });
    expect(seen).toHaveLength(1);
    expect(typeof unsubscribe).toBe('function');
    unsubscribe();
    expect(closeCalled).toBe(true);
    expect(openCount).toBe(0);
  });
});

describe('M10 presence API contract', () => {
  it('GET/POST presence and POST drafts keep session-scoped paths', async () => {
    const calls: Array<{ method: string; url: string; body?: unknown }> = [];
    vi.stubGlobal('fetch', vi.fn(async (url: string, init: RequestInit) => {
      calls.push({ method: init.method ?? '', url, body: init.body ? JSON.parse(String(init.body)) : undefined });
      return { ok: true, json: async () => ({ status: 'ok' }) };
    }));
    const api = new ApiClient('http://localhost:18080', 't');
    const presence = { members: ['c1'], cursors: [], selections: [], drafts: [] };
    await api.getPresence('s1');
    await api.publishPresence('s1', presence);
    await api.publishDraft('s1', 'c1', [{ type: 'line' }]);
    expect(calls[0]).toEqual({ method: 'GET', url: 'http://localhost:18080/v1/sessions/s1/presence', body: undefined });
    expect(calls[1].url).toBe('http://localhost:18080/v1/sessions/s1/presence');
    expect(calls[1].body).toEqual(presence);
    expect(calls[2].url).toBe('http://localhost:18080/v1/sessions/s1/drafts');
    expect(calls[2].body).toEqual({ clientId: 'c1', elements: [{ type: 'line' }] });
  });
});
