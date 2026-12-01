import { describe, expect, it } from 'vitest';
import { WebGLRenderer } from '../src/webgl';

interface FakeGL {
  calls: Array<[string, ...unknown[]]>;
  gl: WebGLRenderingContext;
}

function createFakeGL(): FakeGL {
  const calls: Array<[string, ...unknown[]]> = [];
  const gl = {
    VERTEX_SHADER: 1,
    FRAGMENT_SHADER: 2,
    COMPILE_STATUS: 3,
    LINK_STATUS: 4,
    ARRAY_BUFFER: 5,
    STATIC_DRAW: 6,
    FLOAT: 7,
    COLOR_BUFFER_BIT: 8,
    LINES: 9,
    createShader: () => ({}),
    shaderSource: () => calls.push(['shaderSource']),
    compileShader: () => calls.push(['compileShader']),
    getShaderParameter: () => true,
    createProgram: () => ({}),
    attachShader: () => calls.push(['attachShader']),
    linkProgram: () => calls.push(['linkProgram']),
    getProgramParameter: () => true,
    createBuffer: () => ({}),
    getAttribLocation: () => 0,
    getUniformLocation: (_program: unknown, name: string) => name,
    viewport: () => calls.push(['viewport']),
    clearColor: () => calls.push(['clearColor']),
    clear: () => calls.push(['clear']),
    useProgram: () => calls.push(['useProgram']),
    bindBuffer: () => calls.push(['bindBuffer']),
    bufferData: (_target: unknown, data: Float32Array) =>
      calls.push(['bufferData', data.length]),
    enableVertexAttribArray: () => calls.push(['enableVertexAttribArray']),
    vertexAttribPointer: () => calls.push(['vertexAttribPointer']),
    uniform2f: () => calls.push(['uniform2f']),
    uniform1f: () => calls.push(['uniform1f']),
    uniform4f: () => calls.push(['uniform4f']),
    drawArrays: (_mode: number, _first: number, count: number) =>
      calls.push(['drawArrays', count]),
  };
  return { calls, gl: gl as unknown as WebGLRenderingContext };
}

function createCanvas(gl: WebGLRenderingContext): HTMLCanvasElement {
  return {
    width: 800,
    height: 480,
    clientWidth: 800,
    clientHeight: 480,
    getContext: () => gl,
  } as unknown as HTMLCanvasElement;
}

describe('WebGLRenderer', () => {
  it('initializes shaders, program and buffer', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    expect(renderer.init()).toBe(true);
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      elements: [{ type: 'line', points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] }],
    });
    expect(fake.calls.some((call) => call[0] === 'compileShader')).toBe(true);
    expect(fake.calls.some((call) => call[0] === 'linkProgram')).toBe(true);
    expect(fake.calls.some((call) => call[0] === 'bufferData')).toBe(true);
  });

  it('renders unified geometry and pending layer highlights', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      elements: [{ type: 'line', points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] }, { type: 'circle', radius: 3, x1: 2, y1: 2, x2: 8, y2: 8 }],
    });
    renderer.setLayers([
      {
        changeId: 'c1',
        layerId: 'layer-a',
        authorUserId: 'u1',
        authorClientId: 'client-a',
        clientId: 'client-a',
        payloadJson: '{}',
        contentHash: 'h',
        idempotencyKey: 'k',
        expectedRevision: 7,
        status: 'pending',
      },
    ]);
    renderer.highlightLayer('layer-a');
    const draws = fake.calls.filter((call) => call[0] === 'drawArrays');
    expect(draws.length).toBeGreaterThan(0);
    expect(renderer.snapshot().highlightedLayerId).toBe('layer-a');
    expect(renderer.snapshot().elementCount).toBe(3);
  });

  it('supports pan, zoom and selection', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      elements: [{ type: 'line', points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] }, { type: 'circle', radius: 3, x1: 2, y1: 2, x2: 8, y2: 8 }],
    });
    renderer.pan(12, -8);
    renderer.zoom(1.5, 12, -8);
    renderer.select(1);
    const snapshot = renderer.snapshot();
    expect(snapshot.offsetX).toBe(12);
    expect(snapshot.offsetY).toBe(-8);
    expect(snapshot.scale).toBeCloseTo(0.18, 5);
    expect(snapshot.selectedIndex).toBe(1);
    // 宽高比修正后，世界 (0,0) 落在 NDC x = offsetX * aspect 处。
    expect(renderer.pick(snapshot.offsetX * snapshot.aspect, snapshot.offsetY)).toBe(0);
  });
});


