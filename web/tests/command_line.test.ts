import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiError, type ApiClient } from '../src/api';
import { CommandHistory, completePrefix, DRAW_OPTIONS, matchOption } from '../src/commandLine';
import { AppStore, type GeometryData } from '../src/state';
import { mountApp } from '../src/ui';
import type { WebGLRenderer } from '../src/webgl';

const geometry: GeometryData = {
  schemaVersion: 1, engine: 'test', deterministic: true, elements: [],
};

function makeRenderer(): WebGLRenderer {
  return {
    init: () => true,
    setGeometry: () => undefined,
    setLayers: () => undefined,
    setPreview: () => undefined,
    setPresence: () => undefined,
    highlightLayer: () => undefined,
    select: () => undefined,
    pick: () => null,
    pan: () => undefined,
    zoom: () => undefined,
    resize: () => undefined,
    snapshot: () => ({
      offsetX: 0, offsetY: 0, scale: 1, aspect: 1, selectedIndex: null,
      highlightedLayerId: null, drawCallCount: 0, elementCount: 0,
    }),
  } as unknown as WebGLRenderer;
}

function fakeApi(overrides: Partial<ApiClient> = {}): ApiClient {
  return {
    login: vi.fn(async () => ({ token: 't', userId: 'u', role: 'editor' })),
    setToken: vi.fn(),
    listCommands: vi.fn(async () => ({ count: 3, commands: ['line', 'line_h', 'circle'] })),
    executeCommand: vi.fn(async () => ({ geometry })),
    parsePoint: vi.fn(async (text: string) => {
      if (text === '10,20') return { point: { x: 10, y: 20 } };
      if (text === '@1,2') return { point: { x: 11, y: 22 } };
      if (text === '5<90') return { point: { x: 0, y: 5 } };
      throw new Error('invalid');
    }),
    aiComplete: vi.fn(async () => ({ source: 'tool_call', command: 'line 0,0 1,1' })),
    ...overrides,
  } as unknown as ApiClient;
}

function mount() {
  document.body.innerHTML = '<div id="root"></div>';
  const store = new AppStore();
  store.patch({ role: 'editor' });
  const api = fakeApi();
  const root = document.getElementById('root')!;
  const app = mountApp(root, api, store, makeRenderer);
  const input = document.getElementById('command-input') as HTMLInputElement;
  return { store, api, app, input,
    hint: document.getElementById('command-hint') as HTMLParagraphElement };
}

function key(input: HTMLInputElement, name: string): void {
  input.dispatchEvent(new KeyboardEvent('keydown', { key: name, bubbles: true, cancelable: true }));
}

describe('PC-aligned command line pure logic', () => {
  it('matches option keywords by English key and Chinese label', () => {
    expect(matchOption('c', DRAW_OPTIONS)).toBe('C');
    expect(matchOption('放弃', DRAW_OPTIONS)).toBe('U');
    expect(matchOption('  ESC ', DRAW_OPTIONS)).toBe('ESC');
    expect(matchOption('xyz', DRAW_OPTIONS)).toBeNull();
  });

  it('completes unique candidate with trailing space and multiple with common prefix', () => {
    expect(completePrefix(['line'], 'lin')).toBe('line ');
    expect(completePrefix(['line_h', 'line_v'], 'lin')).toBe('line_');
    expect(completePrefix([], 'lin')).toBe('lin');
  });

  it('persists at most 50 recent commands in session storage', () => {
    const data = new Map<string, string>();
    const storage = {
      getItem: (k: string) => data.get(k) ?? null,
      setItem: (k: string, v: string) => { data.set(k, v); },
    };
    const history = new CommandHistory(storage);
    for (let i = 0; i < 60; i += 1) history.add(`cmd ${i}`);
    expect(history.entries).toHaveLength(50);
    expect(history.last).toBe('cmd 59');
    expect(JSON.parse(data.get('sketchcad.recentCommands')!)).toHaveLength(50);
    expect(new CommandHistory(storage).last).toBe('cmd 59');
  });
});

describe('Web command line keyboard interaction', () => {
  beforeEach(() => { vi.restoreAllMocks(); });

  it('Tab completes from backend command catalog', async () => {
    const { api, input } = mount();
    input.value = 'lin';
    key(input, 'Tab');
    await vi.waitFor(() => expect(api.listCommands).toHaveBeenCalled());
    await vi.waitFor(() => expect(input.value).toBe('line'));
    expect(document.getElementById('command-hint')!.textContent).toContain('候选');
  });

  it('ArrowUp/ArrowDown walk history and empty Enter repeats last command', async () => {
    const { api, input } = mount();
    input.value = 'line 1,1 2,2';
    key(input, 'Enter');
    await vi.waitFor(() => expect(api.executeCommand).toHaveBeenCalledWith('line 1,1 2,2', false));

    input.value = '';
    key(input, 'Enter');
    await vi.waitFor(() => expect(api.executeCommand).toHaveBeenCalledTimes(2));
    expect((api.executeCommand as ReturnType<typeof vi.fn>).mock.calls[1][0]).toBe('line 1,1 2,2');

    input.value = 'other';
    key(input, 'ArrowUp');
    expect(input.value).toBe('line 1,1 2,2');
    key(input, 'ArrowDown');
    expect(input.value).toBe('');
  });

  it('during drawing, option U is intercepted before coordinate parsing', async () => {
    const { api, app, input } = mount();
    app.machine.onActivate('line');
    app.machine.state.pendingPts.push({ x: 1, y: 1 });
    input.value = 'U';
    key(input, 'Enter');
    await vi.waitFor(() => expect(api.parsePoint).not.toHaveBeenCalled());
    expect(app.machine.state.pendingPts).toHaveLength(0);
    expect(input.value).toBe('');
  });

  it('routes all three AI shapes through runToken and confirms dangerous commands', async () => {
    for (const [prompt, source, command] of [
      ['tool', 'tool_call', 'stdpart T形槽用螺栓 M10X100'],
      ['json', 'structured_json', 'line 0,0 10,0'],
      ['plain', 'bare_command', 'circle 5,5 3'],
    ] as const) {
      document.body.innerHTML = '<div id="root"></div>';
      const store = new AppStore();
      store.patch({ role: 'editor' });
      const api = fakeApi({
        aiComplete: vi.fn(async () => ({ source, command })),
      });
      mountApp(document.getElementById('root')!, api, store, makeRenderer);
      (document.getElementById('ai-prompt') as HTMLInputElement).value = prompt;
      (document.getElementById('ai-run-button') as HTMLButtonElement).click();
      await vi.waitFor(() => expect(api.executeCommand).toHaveBeenCalledWith(command, false));
      await vi.waitFor(() => expect(store.state.statusMessage).toBe(`AI ${source}: ${command}`));
    }
  });

  it('AI dangerous command uses shared CONFIRMATION_REQUIRED flow', async () => {
    document.body.innerHTML = '<div id="root"></div>';
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const api = fakeApi({
      aiComplete: vi.fn(async () => ({ source: 'bare_command', command: 'clear' })),
      executeCommand: vi.fn(async (_command: string, confirmed: boolean) => {
        if (!confirmed) {
          throw new ApiError('dangerous command requires confirmation', 200, 'CONFIRMATION_REQUIRED');
        }
        return { geometry };
      }),
    });
    mountApp(document.getElementById('root')!, api, store, makeRenderer);
    (document.getElementById('ai-run-button') as HTMLButtonElement).click();
    await vi.waitFor(() => expect(store.state.pendingConfirmation).toMatchObject({
      token: 'clear', source: 'ai', code: 'CONFIRMATION_REQUIRED',
    }));
    (document.getElementById('confirm-danger-button') as HTMLButtonElement).click();
    await vi.waitFor(() => expect(api.executeCommand).toHaveBeenCalledWith('clear', true));
  });

  it('injects absolute, relative and polar coordinates through backend core parser', async () => {
    for (const [text, expected] of [
      ['10,20', { x: 10, y: 20 }],
      ['@1,2', { x: 11, y: 22 }],
      ['5<90', { x: 0, y: 5 }],
    ] as const) {
      const { api, app, input } = mount();
      app.machine.onActivate('line');
      // 相对坐标基准点：先注入绝对点。
      (api.parsePoint as ReturnType<typeof vi.fn>).mockResolvedValueOnce({ point: { x: 10, y: 20 } });
      input.value = '10,20';
      key(input, 'Enter');
      await vi.waitFor(() => expect(app.machine.state.pendingPts.length).toBe(1));

      input.value = text;
      key(input, 'Enter');
      await vi.waitFor(() => expect(api.parsePoint).toHaveBeenCalledWith(text, 10, 20));
      await vi.waitFor(() => expect(app.machine.state.pendingPts).toHaveLength(0));
      expect(input.value).toBe('');
    }
  });
});
