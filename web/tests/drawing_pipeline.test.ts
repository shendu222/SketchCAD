import { describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { WebGLRenderer } from '../src/webgl';
import { createCanvas, createFakeGL } from './fakeGL';

describe('Web drawing pipeline: API geometry -> WebGL real coordinates', () => {
  it('renders line command geometry with exact backend coordinates', async () => {
    // 服务端负载：几何语义由 core 解析为 render 参数（前端只做参数 → 顶点）。
    const backendGeometry = {
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{
        type: 'line', layerId: 'layer-line', specification: 'line 0,0 10,0',
        points: [{ x: 0, y: 0 }, { x: 10, y: 0 }],
        render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
      }],
    };
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue({
      ok: true, status: 200,
      json: async () => ({ status: 'ok', geometry: backendGeometry, command: 'line 0,0 10,0' }),
    }));
    const api = new ApiClient('http://localhost:18080', 'token');
    const result = await api.executeCommand('line 0,0 10,0');
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    expect(renderer.init()).toBe(true);
    renderer.setGeometry(result.geometry as typeof backendGeometry);
    const bufferData = fake.calls.find((c) => c[0] === 'bufferData');
    expect(bufferData).toBeDefined();
    expect(bufferData?.[1]).toEqual([0, 0, 10, 0]);
    expect(renderer.snapshot().elementCount).toBe(1);
    vi.unstubAllGlobals();
  });

  it('renders circle geometry as sampled segments with real radius', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{
        type: 'circle', radius: 3, x1: 2, y1: 2, x2: 8, y2: 8,
        render: { kind: 'circle', valid: true, center: { x: 5, y: 5 }, radius: 3 },
      }],
    });
    const bufferData = fake.calls.find((c) => c[0] === 'bufferData');
    const vertices = bufferData?.[1] as number[];
    expect(vertices.length).toBe(128 * 4);
    expect(Math.max(...vertices) - Math.min(...vertices)).toBeCloseTo(6, 5);
  });

  it('renders rect from two opposite corners as exactly four closed edges', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{
        type: 'rect',
        points: [{ x: 0, y: 0 }, { x: 10, y: 6 }],
        render: {
          kind: 'rectangle', valid: true, closed: true,
          points: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 6 }, { x: 0, y: 6 }],
        },
      }],
    });
    const bufferData = fake.calls.find((c) => c[0] === 'bufferData');
    const vertices = bufferData?.[1] as number[];
    // 四条边（顶/右/底/左），不包含对角线：4 段 × 2 点 × 2 坐标 = 16 个浮点。
    expect(vertices).toEqual([
      0, 0, 10, 0,
      10, 0, 10, 6,
      10, 6, 0, 6,
      0, 6, 0, 0,
    ]);
  });

  it('does not derive geometry on the frontend when the server render payload is absent', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{ type: 'circle', radius: 3, x1: 2, y1: 2, x2: 8, y2: 8 }],
    });
    expect(fake.calls.some((c) => c[0] === 'bufferData')).toBe(false);
  });
});
