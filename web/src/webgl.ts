import type { GeometryData, GeometryElement, PendingChange, PresenceState } from './state';

export interface WebGLRenderState {
  offsetX: number;
  offsetY: number;
  scale: number;
  aspect: number;
  selectedIndex: number | null;
  highlightedLayerId: string | null;
  drawCallCount: number;
  elementCount: number;
  previewCount: number;
  remoteCursorCount: number;
  remoteDraftCount: number;
}

const VERTEX_SHADER = `
attribute vec2 a_position;
uniform vec2 u_offset;
uniform float u_scale;
uniform float u_aspect;
void main() {
  vec2 p = a_position * u_scale + u_offset;
  p.x *= u_aspect;
  gl_Position = vec4(p, 0.0, 1.0);
}
`;

const FRAGMENT_SHADER = `
precision mediump float;
uniform vec4 u_color;
void main() {
  gl_FragColor = u_color;
}
`;

export class WebGLRenderer {
  private gl: WebGLRenderingContext | null = null;
  private program: WebGLProgram | null = null;
  private buffer: WebGLBuffer | null = null;
  private positionLocation = -1;
  private offsetLocation: WebGLUniformLocation | null = null;
  private scaleLocation: WebGLUniformLocation | null = null;
  private aspectLocation: WebGLUniformLocation | null = null;
  private colorLocation: WebGLUniformLocation | null = null;
  private geometry: GeometryData = { schemaVersion: 1, engine: 'empty', deterministic: true, elements: [] };
  private layers: PendingChange[] = [];
  private preview: GeometryElement[] = [];
  private presence: PresenceState = { members: [], cursors: [], selections: [], drafts: [] };
  private offsetX = 0;
  private offsetY = 0;
  private scale = 0.12;
  private aspect = 1;
  private selectedIndex: number | null = null;
  private highlightedLayerId: string | null = null;
  private drawCallCount = 0;

  constructor(
    readonly canvas: HTMLCanvasElement,
    gl?: WebGLRenderingContext,
  ) {
    this.gl = gl ?? null;
  }

  init(): boolean {
    const gl = this.gl ?? (this.canvas.getContext('webgl') as WebGLRenderingContext | null);
    if (!gl) {
      return false;
    }
    this.gl = gl;

    const vertex = this.compileShader(gl, gl.VERTEX_SHADER, VERTEX_SHADER);
    const fragment = this.compileShader(gl, gl.FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (!vertex || !fragment) {
      return false;
    }

    const program = gl.createProgram();
    if (!program) {
      return false;
    }
    gl.attachShader(program, vertex);
    gl.attachShader(program, fragment);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
      return false;
    }

    this.program = program;
    this.buffer = gl.createBuffer();
    this.positionLocation = gl.getAttribLocation(program, 'a_position');
    this.offsetLocation = gl.getUniformLocation(program, 'u_offset');
    this.scaleLocation = gl.getUniformLocation(program, 'u_scale');
    this.aspectLocation = gl.getUniformLocation(program, 'u_aspect');
    this.colorLocation = gl.getUniformLocation(program, 'u_color');
    this.resize();
    this.render();
    return true;
  }

  private compileShader(
    gl: WebGLRenderingContext,
    type: number,
    source: string,
  ): WebGLShader | null {
    const shader = gl.createShader(type);
    if (!shader) {
      return null;
    }
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      return null;
    }
    return shader;
  }

  resize(): void {
    const ratio = Math.min(window.devicePixelRatio || 1, 2);
    const width = Math.max(1, Math.floor((this.canvas.clientWidth || 800) * ratio));
    const height = Math.max(1, Math.floor((this.canvas.clientHeight || 480) * ratio));
    if (this.canvas.width !== width || this.canvas.height !== height) {
      this.canvas.width = width;
      this.canvas.height = height;
    }
    this.aspect = height / width;
    this.gl?.viewport(0, 0, width, height);
  }

  setGeometry(geometry: GeometryData): void {
    this.geometry = geometry;
    this.render();
  }

  setLayers(layers: PendingChange[]): void {
    this.layers = layers;
    this.render();
  }

  setPreview(elements: GeometryElement[]): void {
    this.preview = elements;
    this.render();
  }

  setPresence(presence: PresenceState): void {
    this.presence = presence;
    this.render();
  }

  pan(dx: number, dy: number): void {
    this.offsetX += dx;
    this.offsetY += dy;
    this.render();
  }

  zoom(factor: number, centerX = 0, centerY = 0): void {
    const next = Math.max(0.01, Math.min(2.0, this.scale * factor));
    const ratio = next / this.scale;
    this.offsetX = centerX - (centerX - this.offsetX) * ratio;
    this.offsetY = centerY - (centerY - this.offsetY) * ratio;
    this.scale = next;
    this.render();
  }

  pick(x: number, y: number): number | null {
    const worldX = (x / this.aspect - this.offsetX) / this.scale;
    const worldY = (y - this.offsetY) / this.scale;
    let best: number | null = null;
    let bestDistance = Infinity;
    for (let i = 0; i < this.geometry.elements.length; ++i) {
      const element = this.geometry.elements[i];
      const points = element.points;
      if (points && points.length >= 2) {
        for (let j = 0; j + 1 < points.length; ++j) {
          const d = distanceToSegment(worldX, worldY, points[j], points[j + 1]);
          if (d < bestDistance) { bestDistance = d; best = i; }
        }
      } else if (typeof element.radius === 'number') {
        const cx = ((element.x1 ?? 0) + (element.x2 ?? 0)) / 2;
        const cy = ((element.y1 ?? 0) + (element.y2 ?? 0)) / 2;
        const d = Math.abs(Math.hypot(worldX - cx, worldY - cy) - element.radius);
        if (d < bestDistance) { bestDistance = d; best = i; }
      }
    }
    return bestDistance <= 25 ? best : null;
  }

  highlightLayer(layerId: string | null): void {
    this.highlightedLayerId = layerId;
    this.render();
  }

  select(index: number | null): void {
    this.selectedIndex = index;
    this.render();
  }

  // 消费统一几何（schemaVersion=1），按真实坐标生成线段顶点。
  // 预览与远端临时图元复用同一生成器，保证预览与提交不产生语义偏差。
  private positionsOf(elements: GeometryElement[]): number[] {
    const positions: number[] = [];
    for (const element of elements) {
      const points = element.points;
      if (element.type === 'rect' && points && points.length === 2) {
        const a = points[0]; const b = points[1];
        positions.push(
          a.x, a.y, b.x, a.y,
          b.x, a.y, b.x, b.y,
          b.x, b.y, a.x, b.y,
          a.x, b.y, a.x, a.y,
        );
      } else if (points && points.length >= 2) {
        for (let i = 0; i + 1 < points.length; ++i) {
          positions.push(points[i].x, points[i].y, points[i + 1].x, points[i + 1].y);
        }
      } else if (element.type === 'circle' || typeof element.radius === 'number') {
        const r = element.radius ?? ((element.x2 ?? 0) - (element.x1 ?? 0)) / 2;
        const cx = ((element.x1 ?? 0) + (element.x2 ?? 0)) / 2;
        const cy = ((element.y1 ?? 0) + (element.y2 ?? 0)) / 2;
        const segments = 48;
        for (let i = 0; i < segments; ++i) {
          const a1 = (i / segments) * Math.PI * 2;
          const a2 = ((i + 1) / segments) * Math.PI * 2;
          positions.push(cx + r * Math.cos(a1), cy + r * Math.sin(a1),
                         cx + r * Math.cos(a2), cy + r * Math.sin(a2));
        }
      }
    }
    return positions;
  }

  private positions(): number[] {
    const positions = this.positionsOf(this.geometry.elements);
    this.layers.forEach((_, index) => {
      const shift = 0.3 * (index + 1);
      positions.push(shift, shift, shift + 2, shift + 1);
    });
    return positions;
  }

  private remotePositions(): number[] {
    const positions: number[] = [];
    for (const draft of this.presence.drafts) {
      positions.push(...this.positionsOf(draft.elements));
    }
    for (const cursor of this.presence.cursors) {
      positions.push(cursor.x - 0.4, cursor.y, cursor.x + 0.4, cursor.y);
      positions.push(cursor.x, cursor.y - 0.4, cursor.x, cursor.y + 0.4);
    }
    return positions;
  }

  render(): void {
    const gl = this.gl;
    if (!gl || !this.program) {
      return;
    }
    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(0.06, 0.08, 0.12, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.useProgram(this.program);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer);
    gl.enableVertexAttribArray(this.positionLocation);
    gl.vertexAttribPointer(this.positionLocation, 2, gl.FLOAT, false, 0, 0);
    gl.uniform2f(this.offsetLocation, this.offsetX, this.offsetY);
    gl.uniform1f(this.scaleLocation, this.scale);
    gl.uniform1f(this.aspectLocation, this.aspect);

    const highlightedIndex = this.layers.findIndex(
      (layer) => layer.layerId === this.highlightedLayerId,
    );
    const geometryColor = highlightedIndex >= 0
      ? [1.0, 0.72, 0.18, 1.0]
      : [0.35, 0.78, 0.95, 1.0];
    const drawBatch = (positions: number[], color: number[]): void => {
      if (positions.length === 0) return;
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(positions), gl.STATIC_DRAW);
      gl.uniform4f(this.colorLocation, color[0], color[1], color[2], color[3]);
      gl.drawArrays(gl.LINES, 0, positions.length / 2);
      this.drawCallCount += 1;
    };

    drawBatch(this.positions(), geometryColor);
    drawBatch(this.positionsOf(this.preview), [0.95, 0.62, 0.28, 1.0]);
    drawBatch(this.remotePositions(), [0.45, 0.95, 0.62, 1.0]);
  }

  snapshot(): WebGLRenderState {
    return {
      offsetX: this.offsetX,
      offsetY: this.offsetY,
      scale: this.scale,
      aspect: this.aspect,
      selectedIndex: this.selectedIndex,
      highlightedLayerId: this.highlightedLayerId,
      drawCallCount: this.drawCallCount,
      elementCount: this.geometry.elements.length + this.layers.length,
      previewCount: this.preview.length,
      remoteCursorCount: this.presence.cursors.length,
      remoteDraftCount: this.presence.drafts.length,
    };
  }
}

function distanceToSegment(px: number, py: number, a: { x: number; y: number }, b: { x: number; y: number }): number {
  const dx = b.x - a.x; const dy = b.y - a.y;
  const len2 = dx * dx + dy * dy;
  if (len2 < 1e-9) return Math.hypot(px - a.x, py - a.y);
  let t = ((px - a.x) * dx + (py - a.y) * dy) / len2;
  t = Math.max(0, Math.min(1, t));
  return Math.hypot(px - (a.x + t * dx), py - (a.y + t * dy));
}
