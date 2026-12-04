import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { AppStore } from '../src/state';
import { mountApp } from '../src/ui';
import { contextMenuItems } from '../src/menu';
import type { WebGLRenderer } from '../src/webgl';
import { createStubRenderer } from './fakeGL';

const stubRenderer: WebGLRenderer = createStubRenderer();

describe('M4 context menu items mirror PC GraphicsView::showContextMenu', () => {
  it('empty context: 全选 / 粘贴 | 缩放范围 / 栅格', () => {
    const items = contextMenuItems(0);
    expect(items.map((item) => item.label)).toEqual(['全选', '粘贴', '缩放范围', '显示栅格']);
    expect(items[0].command).toBe('select_all');
    expect(items[0].local).toBe('select-all');
    expect(items[1].command).toBe('pasteclip');
    expect(items[0].separatorAfter).toBeUndefined();
    expect(items[1].separatorAfter).toBe(true);
  });

  it('grid label reflects the grid state (PC 显示栅格/隐藏栅格)', () => {
    expect(contextMenuItems(0, false)[3].label).toBe('显示栅格');
    expect(contextMenuItems(0, true)[3].label).toBe('隐藏栅格');
  });

  it('selected context: 特性 | 复制 / 删除 | 反选 / 全部不选', () => {
    const items = contextMenuItems(2);
    expect(items.map((item) => item.label)).toEqual(['特性', '复制', '删除', '反选', '全部不选']);
    expect(items[0].local).toBe('properties');
    expect(items[0].separatorAfter).toBe(true);
    expect(items[1].command).toBe('copyclip');
    expect(items[2].local).toBe('delete-selected');
    expect(items[2].separatorAfter).toBe(true);
    expect(items[3].command).toBe('invert');
    expect(items[4].command).toBe('select_none');
  });
});

describe('M4 canvas right-click dispatch', () => {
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

  const rightClickCanvas = (x = 100, y = 100) => {
    const canvas = document.getElementById('canvas')!;
    canvas.dispatchEvent(new MouseEvent('contextmenu', {
      clientX: x,
      clientY: y,
      button: 2,
      bubbles: true,
      cancelable: true,
    }));
  };

  const contextMenu = () => document.getElementById('context-menu')!;
  const menuButtons = () => Array.from(contextMenu().querySelectorAll('button'));

  it('right-click in select state without selection shows the empty context menu', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    mount(api);

    rightClickCanvas();
    expect(contextMenu().hidden).toBe(false);
    expect(menuButtons().map((b) => b.textContent)).toEqual(['全选', '粘贴', '缩放范围', '显示栅格']);

    menuButtons()[0].click(); // 全选
    expect(contextMenu().hidden).toBe(true);
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('select_all', false));
  });

  it('right-click with a selection shows the selected context; 删除 sends delete <id> per token', async () => {
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = mockExecute(api);
    const { store, app } = mount(api);
    store.patch({
      geometry: {
        schemaVersion: 1,
        engine: 'core',
        deterministic: true,
        elements: [
          { id: 1, type: 'line', points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] },
        ],
      },
    });
    app.machine.state.selectedIds = [1];

    rightClickCanvas();
    expect(menuButtons().map((b) => b.textContent)).toEqual(['特性', '复制', '删除', '反选', '全部不选']);

    menuButtons()[2].click(); // 删除
    await vi.waitFor(() => expect(app.machine.state.selectedIds).toEqual([]));
    expect(executeCommand).toHaveBeenCalledWith('delete 1', false);
  });

  it('right-click while drawing keeps the end/cancel semantics (no context menu)', () => {
    const api = new ApiClient('http://localhost:18080');
    mockExecute(api);
    const { app } = mount(api);
    app.machine.onActivate('line');

    rightClickCanvas();
    expect(contextMenu().hidden).toBe(true);
    // 绘制态右键 = 取消当前绘制（回 select 态），与 PC GraphicsView 右键语义一致。
    expect(app.machine.state.activeTool).toBe('select');
  });

  it('readonly role disables command actions but keeps local view actions', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'readonly' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    // 空白上下文：全选/粘贴（命令类）禁用，缩放范围/栅格（本地查看类）可用。
    rightClickCanvas();
    const buttons = menuButtons();
    expect(buttons[0].disabled).toBe(true); // 全选
    expect(buttons[1].disabled).toBe(true); // 粘贴
    expect(buttons[2].disabled).toBe(false); // 缩放范围
    expect(buttons[3].disabled).toBe(false); // 栅格
  });
});
