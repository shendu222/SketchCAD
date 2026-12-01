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

  it('dispatches command menu click through runToken (api.executeCommand)', async () => {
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

    const lineButton = Array.from(document.querySelectorAll<HTMLButtonElement>('.command-item'))
      .find((button) => button.dataset.command === 'line');
    expect(lineButton).toBeDefined();
    lineButton!.click();

    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalled());
    expect(executeCommand.mock.calls[0][0]).toBe('line');
  });
});
