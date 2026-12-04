import type { GeometryData } from '../src/state';
import type { WebGLRenderer } from '../src/webgl';

/**
 * 单元测试用的 WebGL 假实现。
 * 记录所有 GL 调用，并额外记录 uniform4f 的颜色，便于断言「哪一批顶点用了什么颜色」。
 */
export interface FakeGL {
  calls: Array<[string, ...unknown[]]>;
  /** 每次 drawArrays 之前设置的颜色（RGBA，0..1）。 */
  colors: Array<[number, number, number, number]>;
  /** 每次 drawArrays 提交的顶点数。 */
  drawCounts: number[];
  gl: WebGLRenderingContext;
}

export function createFakeGL(): FakeGL {
  const calls: Array<[string, ...unknown[]]> = [];
  const colors: Array<[number, number, number, number]> = [];
  const drawCounts: number[] = [];
  let current: [number, number, number, number] = [0, 0, 0, 1];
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
      calls.push(['bufferData', Array.from(data)]),
    enableVertexAttribArray: () => calls.push(['enableVertexAttribArray']),
    vertexAttribPointer: () => calls.push(['vertexAttribPointer']),
    uniform2f: () => calls.push(['uniform2f']),
    uniform1f: () => calls.push(['uniform1f']),
    uniform4f: (_l: unknown, r: number, g: number, b: number, a: number) => {
      current = [r, g, b, a];
      calls.push(['uniform4f', r, g, b, a]);
    },
    drawArrays: (_mode: number, _first: number, count: number) => {
      colors.push(current);
      drawCounts.push(count);
      calls.push(['drawArrays', count]);
    },
  };
  return { calls, colors, drawCounts, gl: gl as unknown as WebGLRenderingContext };
}

export function createCanvas(gl: WebGLRenderingContext): HTMLCanvasElement {
  return {
    width: 800,
    height: 480,
    clientWidth: 800,
    clientHeight: 480,
    getContext: () => gl,
    addEventListener: () => undefined,
    setPointerCapture: () => undefined,
  } as unknown as HTMLCanvasElement;
}

export function emptyGeometry(): GeometryData {
  return { schemaVersion: 1, engine: 'test', deterministic: true, elements: [] };
}

/**
 * 挂载 UI 用的渲染器桩（无 WebGL 上下文）。
 * 覆盖渲染器的全部对外入口：正式几何、待确认图层、本地临时图元、
 * 远端光标/选中/草稿、框选橡皮筋与视图操作。
 */
export function createStubRenderer(): WebGLRenderer {
  return {
    init: () => true,
    setGeometry: () => undefined,
    setLayers: () => undefined,
    setPreview: () => undefined,
    setLocalDraft: () => undefined,
    setPresence: () => undefined,
    setRemoteCursors: () => undefined,
    setRemoteSelections: () => undefined,
    setRemoteDrafts: () => undefined,
    setMarquee: () => undefined,
    setTrackGuides: () => undefined,
    highlightLayer: () => undefined,
    select: () => undefined,
    selectMany: () => undefined,
    pick: () => null,
    boxSelect: () => [],
    pan: () => undefined,
    zoom: () => undefined,
    zoomAtNdc: () => undefined,
    worldFromNdc: (x: number, y: number) => ({ x, y }),
    worldTolerance: () => 8,
    pixelsPerWorldUnit: () => 1,
    resize: () => undefined,
    snapshot: () => ({
      offsetX: 0, offsetY: 0, scale: 1, aspect: 1, selectedIndex: null,
      highlightedLayerId: null, drawCallCount: 0, elementCount: 0,
      previewCount: 0, remoteCursorCount: 0, remoteDraftCount: 0,
      remoteSelectionCount: 0, localDraftCount: 0, layerCount: 0,
    }),
  } as unknown as WebGLRenderer;
}
