import { describe, expect, it } from 'vitest';
import { WebGLRenderer } from '../src/webgl';
import { createCanvas, createFakeGL } from './fakeGL';

describe('WebGLRenderer', () => {
  it('initializes shaders, program and buffer', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    expect(renderer.init()).toBe(true);
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      elements: [{
        type: 'line',
        points: [{ x: 0, y: 0 }, { x: 10, y: 0 }],
        render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
      }],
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
      elements: [
        {
          type: 'line',
          render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
        },
        {
          type: 'circle',
          radius: 3,
          x1: 2,
          y1: 2,
          x2: 8,
          y2: 8,
          render: { kind: 'circle', valid: true, center: { x: 5, y: 5 }, radius: 3 },
        },
      ],
    });
    renderer.setLayers([
      {
        changeId: 'c1',
        layerId: 'layer-a',
        authorUserId: 'u1',
        authorClientId: 'client-a',
        clientId: 'client-a',
        payloadJson: JSON.stringify({
          schemaVersion: 1,
          engine: 'test',
          deterministic: true,
          elements: [{
            type: 'line',
            layerId: 'layer-a',
            render: { kind: 'line', valid: true, a: { x: 0, y: 5 }, b: { x: 10, y: 5 } },
          }],
        }),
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
    // 2 个正式图元 + 1 个待确认图层内的图元。
    expect(renderer.snapshot().elementCount).toBe(3);
    expect(renderer.snapshot().layerCount).toBe(1);
  });

  it('supports pan, zoom and selection', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      elements: [
        {
          type: 'line',
          render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
        },
        {
          type: 'circle',
          radius: 3,
          x1: 2,
          y1: 2,
          x2: 8,
          y2: 8,
          render: { kind: 'circle', valid: true, center: { x: 5, y: 5 }, radius: 3 },
        },
      ],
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

  it('exposes collaboration render state counters', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setRemoteCursors([{ userId: 'u1', clientId: 'c1', username: 'u', x: 1, y: 2 }]);
    renderer.setRemoteSelections([{ userId: 'u1', clientId: 'c1', ids: [1, 2] }]);
    renderer.setRemoteDrafts([{
      clientId: 'c1',
      elements: [{
        type: 'line',
        points: [{ x: 0, y: 0 }, { x: 5, y: 0 }],
      }],
    }]);
    renderer.setLocalDraft([{
      type: 'line',
      points: [{ x: 0, y: 0 }, { x: 5, y: 0 }],
    }]);
    const snapshot = renderer.snapshot();
    expect(snapshot.remoteCursorCount).toBe(1);
    expect(snapshot.remoteSelectionCount).toBe(1);
    expect(snapshot.remoteDraftCount).toBe(1);
    expect(snapshot.localDraftCount).toBe(1);
    expect(snapshot.layerCount).toBe(0);
  });
});
