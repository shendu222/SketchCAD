import { beforeEach, describe, expect, it, vi } from 'vitest';
import { ApiClient, ApiError } from '../src/api';
import { createCommandBus } from '../src/commands';
import { AppStore, type GeometryData, type PendingChange } from '../src/state';
import { mountApp } from '../src/ui';
import type { WebGLRenderer } from '../src/webgl';

const geometry: GeometryData = {
  schemaVersion: 1,
  engine: 'test',
  deterministic: true,
  elements: [{ type: 'line', points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] }],
};

function fakeApi(
  executeCommand: (command: string, confirmed: boolean) => Promise<unknown>,
): ApiClient {
  return { executeCommand } as unknown as ApiClient;
}

function makeRenderer(): WebGLRenderer {
  return {
    init: () => true,
    setGeometry: () => undefined,
    setLayers: (_layers: PendingChange[]) => undefined,
    setPreview: () => undefined,
    setPresence: () => undefined,
    highlightLayer: () => undefined,
    select: () => undefined,
    pick: () => null,
    pan: () => undefined,
    zoom: () => undefined,
    snapshot: () => ({
      offsetX: 0, offsetY: 0, scale: 1, aspect: 1, selectedIndex: null,
      highlightedLayerId: null, drawCallCount: 0, elementCount: 0,
    }),
  } as unknown as WebGLRenderer;
}

function pointerEvent(type: string, offsetX: number, offsetY: number): Event {
  const event = new Event(type) as PointerEvent;
  Object.defineProperty(event, 'offsetX', { value: offsetX });
  Object.defineProperty(event, 'offsetY', { value: offsetY });
  Object.defineProperty(event, 'pointerId', { value: 1 });
  return event;
}

describe('unified command bus', () => {
  beforeEach(() => {
    document.body.innerHTML = '<div id="root"></div>';
  });

  it('routes menu, canvas and command-line sources through one runToken payload', async () => {
    const executeCommand = vi.fn(async (_command: string, _confirmed: boolean) => ({ geometry }));
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const bus = createCommandBus(fakeApi(executeCommand), store);

    for (const source of ['menu', 'canvas', 'command-line'] as const) {
      const result = await bus.runToken('line 0,0 10,0', { source });
      expect(result.ok).toBe(true);
    }

    expect(executeCommand).toHaveBeenCalledTimes(3);
    for (const call of executeCommand.mock.calls) {
      expect(call).toEqual(['line 0,0 10,0', false]);
    }
    expect(store.state.geometry).toEqual(geometry);
  });

  it('surfaces CONFIRMATION_REQUIRED and resubmits with confirmed=true', async () => {
    const executeCommand = vi.fn(async (_command: string, confirmed: boolean) => {
      if (!confirmed) throw new ApiError('dangerous command requires confirmation', 200, 'CONFIRMATION_REQUIRED');
      return { geometry };
    });
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const bus = createCommandBus(fakeApi(executeCommand), store);

    const first = await bus.runToken('delete all', { source: 'command-line' });
    expect(first.confirmationRequired).toBe(true);
    expect(store.state.pendingConfirmation).toMatchObject({
      token: 'delete all', source: 'command-line', code: 'CONFIRMATION_REQUIRED',
    });

    const second = await bus.confirmPending();
    expect(second.ok).toBe(true);
    expect(executeCommand).toHaveBeenNthCalledWith(2, 'delete all', true);
    expect(store.state.pendingConfirmation).toBeNull();
  });

  it('blocks readonly locally and surfaces server PermissionDenied code 3', async () => {
    const executeCommand = vi.fn(async (_command: string, _confirmed: boolean) => ({ geometry }));
    const readonlyStore = new AppStore();
    readonlyStore.patch({ role: 'viewer' });
    const readonlyBus = createCommandBus(fakeApi(executeCommand), readonlyStore);
    const denied = await readonlyBus.runToken('line 0,0 1,1', { source: 'menu' });
    expect(denied.code).toBe(3);
    expect(executeCommand).not.toHaveBeenCalled();

    const serverExecute = vi.fn(async () => {
      throw new ApiError('FORBIDDEN', 200, 3);
    });
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const bus = createCommandBus(fakeApi(serverExecute), store);
    const result = await bus.runToken('line 0,0 1,1', { source: 'menu' });
    expect(result.code).toBe(3);
    expect(result.ok).toBe(false);
  });

  it('wires command input, menu action and canvas tool to the same endpoint', async () => {
    const executeCommand = vi.fn(async (_command: string, _confirmed: boolean) => ({ geometry }));
    const api = fakeApi(executeCommand);
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const root = document.getElementById('root')!;
    mountApp(root, api, store, makeRenderer);

    (document.getElementById('command-input') as HTMLInputElement).value = 'line 0,0 10,0';
    (document.getElementById('execute-command-button') as HTMLButtonElement).click();
    (document.getElementById('stdpart-button') as HTMLButtonElement).click();

    const canvas = document.getElementById('canvas') as HTMLCanvasElement;
    canvas.setPointerCapture = () => undefined;
    const toolSelect = document.getElementById('canvas-tool') as HTMLSelectElement;
    toolSelect.value = 'line';
    toolSelect.dispatchEvent(new Event('change'));
    canvas.dispatchEvent(pointerEvent('pointerdown', 10, 10));
    canvas.dispatchEvent(pointerEvent('pointerup', 10, 10));
    canvas.dispatchEvent(pointerEvent('pointerdown', 20, 20));
    canvas.dispatchEvent(pointerEvent('pointerup', 20, 20));

    await Promise.resolve();
    await Promise.resolve();

    expect(executeCommand).toHaveBeenCalledTimes(3);
    expect(executeCommand.mock.calls[0]).toEqual(['line 0,0 10,0', false]);
    expect(String(executeCommand.mock.calls[1][0])).toMatch(/^stdpart /);
    expect(String(executeCommand.mock.calls[2][0])).toMatch(/^line -?\d/);
  });

  it('clear button executes a confirmed clear and empties the canvas geometry', async () => {
    const emptyGeometry: GeometryData = {
      schemaVersion: 1, engine: 'test', deterministic: true, elements: [],
    };
    const executeCommand = vi.fn(async (command: string, confirmed: boolean) => {
      if (command === 'clear' && confirmed) return { geometry: emptyGeometry };
      return { geometry };
    });
    const store = new AppStore();
    store.patch({ role: 'editor', geometry });
    const root = document.getElementById('root')!;
    mountApp(root, fakeApi(executeCommand), store, makeRenderer);

    (document.getElementById('clear-button') as HTMLButtonElement).click();
    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('clear', true));
    await vi.waitFor(() => expect(store.state.geometry.elements).toHaveLength(0));
  });

  it('Enter in the command input executes the typed command', async () => {
    const executeCommand = vi.fn(async (_command: string, _confirmed: boolean) => ({ geometry }));
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const root = document.getElementById('root')!;
    mountApp(root, fakeApi(executeCommand), store, makeRenderer);

    const input = document.getElementById('command-input') as HTMLInputElement;
    input.value = 'line 1,1 2,2';
    input.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true }));

    await vi.waitFor(() => expect(executeCommand).toHaveBeenCalledWith('line 1,1 2,2', false));
  });

  it('canvas tool options mirror the drawing menu commands', () => {
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const root = document.getElementById('root')!;
    mountApp(root, fakeApi(async () => ({ geometry })), store, makeRenderer);

    const drawMenu = Array.from(document.querySelectorAll<HTMLDetailsElement>('#menubar details.menu'))
      .find((details) => details.querySelector('summary')?.textContent === '绘图')!;
    const menuCommands = Array.from(drawMenu.querySelectorAll<HTMLButtonElement>('.command-item'))
      .map((button) => button.dataset.command!);
    const toolValues = Array.from((document.getElementById('canvas-tool') as HTMLSelectElement).options)
      .map((option) => option.value);

    expect(toolValues[0]).toBe('select');
    expect(menuCommands.length).toBeGreaterThan(5);
    for (const command of menuCommands) {
      expect(toolValues).toContain(command);
    }
  });

  it('non-drawing menu command requiring args prefills the command line', async () => {
    const executeCommand = vi.fn(async (_command: string, _confirmed: boolean) => {
      throw new ApiError('core command failed: move', 200, 'INVALID_ARGUMENT');
    });
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const root = document.getElementById('root')!;
    mountApp(root, fakeApi(executeCommand), store, makeRenderer);

    const moveButton = Array.from(document.querySelectorAll<HTMLButtonElement>('.command-item'))
      .find((button) => button.dataset.command === 'move')!;
    moveButton.click();

    await vi.waitFor(() => {
      expect((document.getElementById('command-input') as HTMLInputElement).value).toBe('move ');
    });
    expect(store.state.statusMessage).toContain('需要参数');
  });

  it('shows a clickable confirmation control after CONFIRMATION_REQUIRED', async () => {
    let confirmed = false;
    const executeCommand = vi.fn(async (_command: string, flag: boolean) => {
      if (!flag) throw new ApiError('confirm required', 200, 'CONFIRMATION_REQUIRED');
      confirmed = true;
      return { geometry };
    });
    const store = new AppStore();
    store.patch({ role: 'editor' });
    const root = document.getElementById('root')!;
    mountApp(root, fakeApi(executeCommand), store, makeRenderer);

    (document.getElementById('command-input') as HTMLInputElement).value = 'delete all';
    (document.getElementById('execute-command-button') as HTMLButtonElement).click();
    await Promise.resolve();
    await Promise.resolve();

    const panel = document.getElementById('confirmation-panel') as HTMLDivElement;
    const button = document.getElementById('confirm-danger-button') as HTMLButtonElement;
    expect(panel.hidden).toBe(false);
    expect(button.disabled).toBe(false);
    button.click();
    await Promise.resolve();
    await Promise.resolve();

    expect(confirmed).toBe(true);
    expect(panel.hidden).toBe(true);
  });
});
