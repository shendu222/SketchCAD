import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { AppStore } from '../src/state';
import { mountApp } from '../src/ui';
import type { PendingChange } from '../src/state';
import type { WebGLRenderer } from '../src/webgl';

const stubRenderer = {
  init: () => true,
  setGeometry: () => undefined,
  setLayers: (_layers: PendingChange[]) => undefined,
  setPreview: () => undefined,
  setPresence: () => undefined,
  highlightLayer: () => undefined,
} as unknown as WebGLRenderer;

describe('M4 menubar single source + command bus dispatch', () => {
  beforeEach(() => {
    document.body.innerHTML = '<div id="root"></div>';
  });

  it('renders feature (32) and command (223) menu items from synced PC catalogs', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    expect(document.querySelectorAll('[data-feature]')).toHaveLength(32);
    expect(document.querySelectorAll('.command-item')).toHaveLength(223);
  });

  it('disables feature menu item without required selection and shows reason', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    const circleMark = Array.from(document.querySelectorAll<HTMLButtonElement>('[data-feature]'))
      .find((button) => button.dataset.feature === 'CircleMark');
    expect(circleMark).toBeDefined();
    expect(circleMark!.disabled).toBe(true);
    expect(circleMark!.title).toContain('圆');
  });

  it('dispatches non-drawing command menu click through runToken (api.executeCommand)', async () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const api = new ApiClient('http://localhost:18080');
    const executeCommand = vi.fn(async (_command: string, _confirmed?: boolean) => ({
      status: 'ok',
      geometry: { schemaVersion: 1, engine: 'core', deterministic: true, elements: [] },
    }));
    vi.spyOn(api, 'executeCommand').mockImplementation(executeCommand);
    mountApp(root, api, store, () => stubRenderer);

    const moveButton = Array.from(document.querySelectorAll<HTMLButtonElement>('.command-item'))
      .find((button) => button.dataset.command === 'move');
    expect(moveButton).toBeDefined();
    moveButton!.click();

    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalled());
    expect(executeCommand.mock.calls[0][0]).toBe('move');
  });

  it('activates the canvas tool and closes the menu when a drawing command is clicked', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const { machine } = mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    const lineButton = Array.from(document.querySelectorAll<HTMLButtonElement>('.command-item'))
      .find((button) => button.dataset.command === 'line');
    expect(lineButton).toBeDefined();
    const menu = lineButton!.closest('details')!;
    menu.open = true;
    lineButton!.click();

    expect(machine.state.activeTool).toBe('line');
    // 选中菜单项后应立即收起下拉，避免"点击无响应"的观感。
    expect(menu.open).toBe(false);
  });

  it('keeps only one menu open at a time (accordion)', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    const menus = Array.from(document.querySelectorAll<HTMLDetailsElement>('#menubar details.menu'));
    expect(menus.length).toBeGreaterThan(1);
    const firstSummary = menus[0].querySelector('summary')!;
    const secondSummary = menus[1].querySelector('summary')!;
    firstSummary.click();
    expect(menus[0].open).toBe(true);
    secondSummary.click();
    // 展开第二个菜单时应自动收起第一个，避免多个下拉同时弹出遮挡界面。
    expect(menus[0].open).toBe(false);
    expect(menus[1].open).toBe(true);
  });
});
