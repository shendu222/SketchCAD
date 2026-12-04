import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { AppStore } from '../src/state';
import { mountApp } from '../src/ui';
import {
  commandEntries,
  filterCommands,
  fuzzyScore,
  matchesShortcut,
  parseShortcut,
  pushRecent,
  shortcutBindings,
} from '../src/menu';
import type { WebGLRenderer } from '../src/webgl';
import { createStubRenderer } from './fakeGL';

const stubRenderer: WebGLRenderer = createStubRenderer();

describe('M4 shortcut labels parsed from QKeySequence form', () => {
  it('parses modifier + key labels', () => {
    expect(parseShortcut('Ctrl+Z')).toEqual({ ctrl: true, shift: false, alt: false, key: 'z' });
    expect(parseShortcut('Ctrl+Shift+C')).toEqual({ ctrl: true, shift: true, alt: false, key: 'c' });
    expect(parseShortcut('F5')).toEqual({ ctrl: false, shift: false, alt: false, key: 'f5' });
    expect(parseShortcut('Esc')).toEqual({ ctrl: false, shift: false, alt: false, key: 'escape' });
  });

  it('rejects menu-path pseudo-shortcuts (e.g. 绘图>标准件)', () => {
    expect(parseShortcut('绘图>标准件')).toBeNull();
    expect(parseShortcut('')).toBeNull();
  });

  it('generates the binding table from the synced PC catalog (no local second list)', () => {
    const bindings = shortcutBindings();
    const byCommand = new Map(bindings.map((b) => [b.command, b]));
    expect(byCommand.get('undo')?.label).toBe('Ctrl+Z');
    expect(byCommand.get('redo')?.label).toBe('Ctrl+Y');
    expect(byCommand.get('select_all')?.label).toBe('Ctrl+A');
    expect(byCommand.get('select_none')?.label).toBe('Esc');
    expect(byCommand.get('copyclip')?.label).toBe('Ctrl+C');
    expect(byCommand.get('copybase')?.label).toBe('Ctrl+Shift+C');
    expect(byCommand.get('pasteclip')?.label).toBe('Ctrl+V');
    expect(byCommand.get('pasteblock')?.label).toBe('Ctrl+Shift+V');
    expect(byCommand.get('regen')?.label).toBe('F5');
    expect(byCommand.get('help')?.label).toBe('F1');
    // 交互层命令在目录中有快捷键（表不丢），但派发层过滤（见派发用例）。
    expect(byCommand.has('ortho')).toBe(true);
    expect(byCommand.has('grid')).toBe(true);
    expect(byCommand.has('polar')).toBe(true);
  });

  it('matches events with exact modifier semantics (PC QShortcut behavior)', () => {
    const binding = { label: 'Ctrl+A', ctrl: true, shift: false, alt: false, key: 'a', command: 'select_all' };
    expect(matchesShortcut({ key: 'a', ctrlKey: true, shiftKey: false, altKey: false, metaKey: false }, binding)).toBe(true);
    // 键名大小写不敏感
    expect(matchesShortcut({ key: 'A', ctrlKey: true, shiftKey: false, altKey: false, metaKey: false }, binding)).toBe(true);
    expect(matchesShortcut({ key: 'a', ctrlKey: false, shiftKey: false, altKey: false, metaKey: false }, binding)).toBe(false);
    expect(matchesShortcut({ key: 'a', ctrlKey: true, shiftKey: true, altKey: false, metaKey: false }, binding)).toBe(false);
    expect(matchesShortcut({ key: 'a', ctrlKey: true, shiftKey: false, altKey: false, metaKey: true }, binding)).toBe(false);
  });
});

describe('M4 global shortcut dispatch through the unified command bus', () => {
  beforeEach(() => {
    document.body.innerHTML = '<div id="root"></div>';
  });

  const mount = (api: ApiClient) => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    return { store, app: mountApp(root, api, store, () => stubRenderer) };
  };

  const mockExecute = (api: ApiClient) => {
    const executeCommand = vi.fn(async () => ({
      status: 'ok',
      geometry: { schemaVersion: 1, engine: 'core', deterministic: true, elements: [] },
    }));
    vi.spyOn(api, 'executeCommand').mockImplementation(executeCommand);
    return executeCommand;
  };

  const press = (init: KeyboardEventInit) =>
    window.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, cancelable: true, ...init }));

  it('Ctrl+Z dispatches undo through runToken (api.executeCommand)', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    mount(api);
    press({ key: 'z', ctrlKey: true });
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('undo', false));
  });

  it('Ctrl+A dispatches select_all through the same bus', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    mount(api);
    press({ key: 'a', ctrlKey: true });
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('select_all', false));
  });

  it('Ctrl+Shift+K (MainWindow extra key) clears the selection set', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    const { app } = mount(api);
    app.machine.state.selectedIds = [1, 2];
    press({ key: 'k', ctrlKey: true, shiftKey: true });
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('select_none', false));
    expect(app.machine.state.selectedIds).toEqual([]);
  });

  it('Delete removes selected elements one id per token (PC DeleteCommand contract)', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    const { store, app } = mount(api);
    store.patch({
      geometry: {
        schemaVersion: 1,
        engine: 'core',
        deterministic: true,
        elements: [
          { id: 1, type: 'line' },
          { id: 2, type: 'circle' },
        ],
      },
    });
    app.machine.state.selectedIds = [1, 2];
    press({ key: 'Delete' });
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledTimes(2));
    expect(executeCommand).toHaveBeenNthCalledWith(1, 'delete 1', false);
    expect(executeCommand).toHaveBeenNthCalledWith(2, 'delete 2', false);
    expect(app.machine.state.selectedIds).toEqual([]);
  });

  it('does not hijack shortcut keys while an input field is focused', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    mount(api);
    // 真实浏览器中键盘事件从聚焦元素出发冒泡到 window；直接 dispatch 到输入框
    // 才会让 window 监听器看到 target 为 INPUT（window.dispatchEvent 的 target 是 window）。
    const input = document.getElementById('command-input')!;
    input.focus();
    input.dispatchEvent(new KeyboardEvent('keydown', {
      key: 'z',
      ctrlKey: true,
      bubbles: true,
      cancelable: true,
    }));
    await new Promise((resolve) => setTimeout(resolve, 50));
    expect(executeCommand).not.toHaveBeenCalled();
  });

  it('F8 keeps the local interaction semantics (not sent as a backend token)', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    mount(api);
    press({ key: 'F8' });
    await new Promise((resolve) => setTimeout(resolve, 50));
    // 正交 = 本地交互开关（画布「正交 F8」按钮同源），不产生后端命令。
    expect(executeCommand).not.toHaveBeenCalled();
  });
});

describe('M4 palette alias channel and recent pins (PC CommandPaletteModel semantics)', () => {
  it('alias channel scores with base 80 (below name 100 / title 90)', () => {
    const line = commandEntries.find((entry) => entry.name === 'line')!;
    expect(line.aliases).toContain('l');
    expect(fuzzyScore('l', line)).toBe(160); // 别名精确 = 80*2
    expect(fuzzyScore('line', line)).toBe(200);
  });

  it('filterCommands matches via the alias channel', () => {
    const hits = filterCommands('l');
    expect(hits.some((entry) => entry.name === 'line')).toBe(true);
  });

  it('empty query pins recent commands first (dedup, original order kept after)', () => {
    const ordered = filterCommands('', commandEntries, ['rect', 'line']);
    expect(ordered[0].name).toBe('rect');
    expect(ordered[1].name).toBe('line');
    expect(ordered.filter((entry) => entry.name === 'line')).toHaveLength(1);
    expect(ordered).toHaveLength(commandEntries.length);
  });

  it('pushRecent dedups and caps at maxKeep (default 10, PC pushRecent)', () => {
    let recent: string[] = [];
    for (let i = 0; i < 12; i += 1) recent = pushRecent(recent, `cmd${i}`);
    expect(recent).toHaveLength(10);
    expect(recent[0]).toBe('cmd11');
    recent = pushRecent(recent, 'cmd11');
    expect(recent).toHaveLength(10);
    expect(recent.filter((name) => name === 'cmd11')).toHaveLength(1);
  });
});
