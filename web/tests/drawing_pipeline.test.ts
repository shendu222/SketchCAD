import { describe, expect, it, vi } from 'vitest';
import { ApiClient } from '../src/api';
import { WebGLRenderer } from '../src/webgl';

interface FakeGL { calls: Array<[string, ...unknown[]]>; gl: WebGLRenderingContext; }

function createFakeGL(): FakeGL {
  const calls: Array<[string, ...unknown[]]> = [];
  const gl = {
    VERTEX_SHADER: 1, FRAGMENT_SHADER: 2, COMPILE_STATUS: 3, LINK_STATUS: 4,
    ARRAY_BUFFER: 5, STATIC_DRAW: 6, FLOAT: 7, COLOR_BUFFER_BIT: 8, LINES: 9,
    createShader: () => ({}), shaderSource: () => calls.push(['shaderSource']),
    compileShader: () => calls.push(['compileShader']), getShaderParameter: () => true,
    createProgram: () => ({}), attachShader: () => calls.push(['attachShader']),
    linkProgram: () => calls.push(['linkProgram']), getProgramParameter: () => true,
    createBuffer: () => ({}), getAttribLocation: () => 0,
    getUniformLocation: (_p: unknown, name: string) => name,
    viewport: () => calls.push(['viewport']), clearColor: () => calls.push(['clearColor']),
    clear: () => calls.push(['clear']), useProgram: () => calls.push(['useProgram']),
    bindBuffer: () => calls.push(['bindBuffer']),
    bufferData: (_t: unknown, d: Float32Array) => calls.push(['bufferData', Array.from(d)]),
    enableVertexAttribArray: () => calls.push(['enableVertexAttribArray']),
    vertexAttribPointer: () => calls.push(['vertexAttribPointer']),
    uniform2f: () => calls.push(['uniform2f']), uniform1f: () => calls.push(['uniform1f']),
    uniform4f: () => calls.push(['uniform4f']),
    drawArrays: (_m: number, _f: number, c: number) => calls.push(['drawArrays', c]),
  };
  return { calls, gl: gl as unknown as WebGLRenderingContext };
}

function createCanvas(gl: WebGLRenderingContext): HTMLCanvasElement {
  return {
    width: 800, height: 480, clientWidth: 800, clientHeight: 480,
    getContext: () => gl, addEventListener: () => undefined,
    setPointerCapture: () => undefined,
  } as unknown as HTMLCanvasElement;
}

describe('Web drawing pipeline: API geometry -> WebGL real coordinates', () => {
  it('renders line command geometry with exact backend coordinates', async () => {
    const backendGeometry = {
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{
        type: 'line', layerId: 'layer-line', specification: 'line 0,0 10,0',
        points: [{ x: 0, y: 0 }, { x: 10, y: 0 }],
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
      elements: [{ type: 'circle', radius: 3, x1: 2, y1: 2, x2: 8, y2: 8 }],
    });
    const bufferData = fake.calls.find((c) => c[0] === 'bufferData');
    const vertices = bufferData?.[1] as number[];
    expect(vertices.length).toBe(48 * 4);
    expect(Math.max(...vertices) - Math.min(...vertices)).toBeCloseTo(6, 5);
  });

  it('renders rect from two opposite corners as exactly four closed edges', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1, engine: 'core-element-adapter', deterministic: true,
      elements: [{ type: 'rect', points: [{ x: 0, y: 0 }, { x: 10, y: 6 }] }],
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
});
