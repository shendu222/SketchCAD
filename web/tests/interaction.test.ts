import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { describe, expect, it } from 'vitest';
import { findSnap, gripHandles, InteractionMachine, type InteractionContext } from '../src/interaction';
import { renderPolylines, segmentsFromPolylines } from '../src/webgl';
import type { GeometryData } from '../src/state';

const emptyGeometry: GeometryData = {
  schemaVersion: 1, engine: 'test', deterministic: true, elements: [],
};

const context = (geometry: GeometryData = emptyGeometry): InteractionContext => ({
  geometry,
  scale: 1,
  tolerancePx: 8,
  gridStep: 10,
});

describe('platform-independent interaction state machine', () => {
  it('keeps field and event names aligned with the C++ contract header', () => {
    const header = readFileSync(
      resolve(process.cwd(), '../src/core/InteractionStateContract.h'),
      'utf-8',
    );
    for (const token of [
      'activeTool', 'pendingPts', 'previewElements', 'snapMode', 'ortho', 'polar', 'selectedIds',
      'onPress', 'onMove', 'onRelease', 'onOption', 'onPoint', 'onCancel',
    ]) {
      expect(header).toContain(token);
    }
  });

  it('builds a line token and shares preview geometry with the committed element', () => {
    const machine = new InteractionMachine();
    machine.onActivate('line');
    machine.onPress({ x: 0, y: 0 }, context());
    machine.onMove({ x: 10, y: 0 }, context());
    expect(machine.state.previewElements[0].type).toBe('line');

    const result = machine.onPress({ x: 10, y: 0 }, context());
    expect(result.token).toBe('line 0.000,0.000 10.000,0.000');
    expect(machine.state.pendingPts).toHaveLength(0);
    expect(machine.state.previewElements).toHaveLength(0);
  });

  it('shares one geometry generator between preview and committed element', () => {
    const machine = new InteractionMachine();
    machine.onActivate('line');
    machine.onPress({ x: 1, y: 2 }, context());
    machine.onMove({ x: 7, y: 2 }, context());
    const preview = machine.state.previewElements[0];
    expect(preview.render).toEqual({
      kind: 'line', valid: true, a: { x: 1, y: 2 }, b: { x: 7, y: 2 },
    });

    const previewVertices = segmentsFromPolylines(renderPolylines(preview.render!), false, 0);
    const committedVertices = segmentsFromPolylines(renderPolylines({
      kind: 'line', valid: true, a: { x: 1, y: 2 }, b: { x: 7, y: 2 },
    }), false, 0);
    expect(previewVertices).toEqual(committedVertices);
    expect(previewVertices).toEqual([1, 2, 7, 2]);
  });

  it('gives rect/circle/arc previews server-shaped render params', () => {
    const rect = new InteractionMachine();
    rect.onActivate('rect');
    rect.onPoint({ x: 0, y: 0 }, context());
    rect.onMove({ x: 10, y: 6 }, context());
    expect(rect.state.previewElements[0].render?.kind).toBe('rectangle');
    expect(rect.state.previewElements[0].render?.points).toHaveLength(4);

    const circle = new InteractionMachine();
    circle.onActivate('circle');
    circle.onPoint({ x: 5, y: 5 }, context());
    circle.onMove({ x: 8, y: 5 }, context());
    expect(circle.state.previewElements[0].render?.kind).toBe('circle');
    expect(circle.state.previewElements[0].render?.radius).toBe(3);

    const arc = new InteractionMachine();
    arc.onActivate('arc');
    arc.onPoint({ x: 0, y: 0 }, context());
    arc.onPoint({ x: 10, y: 0 }, context());
    arc.onPoint({ x: 10, y: 0 }, context());
    arc.onMove({ x: 0, y: 10 }, context());
    expect(arc.state.previewElements[0].render?.kind).toBe('arc');
    expect(arc.state.previewElements[0].render?.sweepDeg).toBe(90);
  });

  it('supports circle, rect and arc minimum loops', () => {
    const circle = new InteractionMachine();
    circle.onActivate('circle');
    circle.onPoint({ x: 5, y: 5 }, context());
    expect(circle.onPoint({ x: 8, y: 5 }, context()).token).toBe('circle 5.000,5.000 3.000');

    const rect = new InteractionMachine();
    rect.onActivate('rect');
    rect.onPoint({ x: 0, y: 0 }, context());
    expect(rect.onPoint({ x: 10, y: 5 }, context()).token).toBe('rect 0.000,0.000 10.000,5.000');

    const arc = new InteractionMachine();
    arc.onActivate('arc');
    arc.onPoint({ x: 0, y: 0 }, context());
    arc.onPoint({ x: 10, y: 0 }, context());
    arc.onPoint({ x: 10, y: 0 }, context());
    expect(arc.onPoint({ x: 0, y: 10 }, context()).token).toBe('arc 0.000,0.000 10.000 0.000 90.000');
  });

  it('applies F8 ortho and F9 grid like the desktop tools', () => {
    const ortho = new InteractionMachine();
    ortho.onActivate('line');
    ortho.onOption('F8');
    ortho.onPoint({ x: 0, y: 0 }, context());
    expect(ortho.onPoint({ x: 3, y: 10 }, context()).token).toBe('line 0.000,0.000 0.000,10.000');

    const grid = new InteractionMachine();
    grid.onActivate('line');
    grid.onOption('F9');
    grid.onPoint({ x: 0, y: 0 }, context());
    expect(grid.onPoint({ x: 13, y: 17 }, context()).token).toBe('line 0.000,0.000 10.000,20.000');
  });

  it('snaps to existing endpoints within the 8px/scale tolerance', () => {
    const geometry: GeometryData = {
      ...emptyGeometry,
      elements: [{ type: 'line', points: [{ x: 20, y: 20 }, { x: 40, y: 40 }] }],
    };
    const machine = new InteractionMachine();
    machine.onActivate('line');
    machine.onOption('ENDPOINT');
    machine.onPoint({ x: 0, y: 0 }, context(geometry));
    expect(machine.onPoint({ x: 20.1, y: 20.1 }, context(geometry)).token)
      .toBe('line 0.000,0.000 20.000,20.000');
  });

  it('snaps to midpoint, center, quadrant and intersection with PC priority', () => {
    const geometry: GeometryData = {
      ...emptyGeometry,
      elements: [
        { type: 'line', render: { kind: 'line', valid: true, a: { x: 0, y: 5 }, b: { x: 10, y: 5 } } },
        { type: 'line', render: { kind: 'line', valid: true, a: { x: 5, y: 0 }, b: { x: 5, y: 10 } } },
        { type: 'circle', render: { kind: 'circle', valid: true, center: { x: 20, y: 0 }, radius: 5 } },
      ],
    };
    expect(findSnap({ x: 5.1, y: 5.1 }, geometry.elements, 1, null, ['intersection'])?.type).toBe('intersection');
    expect(findSnap({ x: 5.1, y: 5.1 }, geometry.elements, 1, null, ['intersection'])?.point).toEqual({ x: 5, y: 5 });
    expect(findSnap({ x: 5.1, y: 5.2 }, geometry.elements, 1, null, ['midpoint'])?.type).toBe('midpoint');
    expect(findSnap({ x: 20.2, y: 0.2 }, geometry.elements, 1, null, ['center'])?.type).toBe('center');
    expect(findSnap({ x: 25.2, y: 0.1 }, geometry.elements, 1, null, ['quadrant'])?.type).toBe('quadrant');
    expect(findSnap({ x: 40, y: 40 }, geometry.elements, 1)).toBeNull();
  });

  it('completes ellipse, spline, hatch and dim interaction loops', () => {
    const ellipse = new InteractionMachine();
    ellipse.onActivate('ellipse');
    ellipse.onPoint({ x: 0, y: 0 }, context());
    ellipse.onPoint({ x: 10, y: 0 }, context());
    expect(ellipse.onPoint({ x: 0, y: 5 }, context()).token)
      .toBe('ellipse 0.000,0.000 10.000 5.000');

    const spline = new InteractionMachine();
    spline.onActivate('spline');
    spline.onPoint({ x: 0, y: 0 }, context());
    spline.onPoint({ x: 5, y: 5 }, context());
    expect(spline.onPoint({ x: 10, y: 0 }, context()).token).toBeUndefined();
    expect(spline.onOption('ENTER').token)
      .toBe('spline 0.000,0.000 5.000,5.000 10.000,0.000');

    const hatchGeometry: GeometryData = {
      ...emptyGeometry,
      elements: [{
        id: 7,
        type: 'circle',
        render: { kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 10 },
      }],
    };
    const hatch = new InteractionMachine();
    hatch.onActivate('hatch');
    expect(hatch.onPoint({ x: 1, y: 1 }, context(hatchGeometry)).tokens)
      .toEqual(['select_entity 7', 'hatch']);

    const dim = new InteractionMachine();
    dim.onActivate('dim');
    dim.onPoint({ x: 0, y: 0 }, context());
    dim.onPoint({ x: 10, y: 0 }, context());
    expect(dim.onPoint({ x: 5, y: 6 }, context()).token)
      .toBe('dim linear 0.000,0.000 10.000,0.000 5.000,6.000');
  });

  it('exposes endpoint, midpoint, center and radius grip handles', () => {
    const line = gripHandles({
      type: 'line', render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
    });
    expect(line.map((h) => h.index)).toEqual([0, 1, -1]);
    expect(line[2]).toMatchObject({ kind: 'midpoint', point: { x: 5, y: 0 } });

    const circle = gripHandles({
      type: 'circle', render: { kind: 'circle', valid: true, center: { x: 5, y: 5 }, radius: 3 },
    });
    expect(circle[0]).toMatchObject({ index: 0, kind: 'center' });
    expect(circle[1]).toMatchObject({ index: 1, kind: 'radius', point: { x: 8, y: 5 } });

    const rect = gripHandles({
      type: 'rect',
      render: {
        kind: 'rectangle', valid: true, closed: true,
        points: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 6 }, { x: 0, y: 6 }],
      },
    });
    expect(rect).toHaveLength(5);
    expect(rect[4]).toMatchObject({ index: -1, kind: 'midpoint', point: { x: 5, y: 3 } });
  });

  it('inherits the polar base direction and exposes track guides', () => {
    const machine = new InteractionMachine();
    machine.onActivate('line');
    machine.onOption('P');
    const ctx = { ...context(), toleranceWorld: 1 };
    // 上一段方向为 0°，极轴基点 (10,0)：光标稍偏离水平线应吸附并产生虚线。
    machine.state.pendingPts = [{ x: 0, y: 0 }, { x: 10, y: 0 }];
    machine.onMove({ x: 20, y: 0.5 }, ctx);
    expect(machine.state.trackGuides).toHaveLength(1);
    expect(machine.state.trackGuides[0].origin).toEqual({ x: 10, y: 0 });
    expect(machine.state.trackGuides[0].dir.x).toBeCloseTo(1, 6);
    expect(machine.state.trackGuides[0].dir.y).toBeCloseTo(0, 6);
    expect(machine.state.previewElements[0].points?.[1].y).toBeCloseTo(0, 6);

    // 正交开启时极轴让位，辅助线清空。
    machine.onOption('F8');
    machine.onMove({ x: 20, y: 0.5 }, ctx);
    expect(machine.state.trackGuides).toHaveLength(0);
  });

  it('computes perpendicular foot and tangent points', () => {
    const elements: GeometryData['elements'] = [
      { type: 'line', render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } } },
      { type: 'circle', render: { kind: 'circle', valid: true, center: { x: 20, y: 0 }, radius: 5 } },
    ];
    const foot = findSnap({ x: 3.1, y: 0.4 }, elements, 1, null, ['perpendicular']);
    expect(foot?.type).toBe('perpendicular');
    expect(foot?.point.x).toBeCloseTo(3.1, 5);
    expect(foot?.point.y).toBeCloseTo(0, 5);

    const tangent = findSnap({ x: 18.75, y: 4.34 }, elements, 1, { x: 0, y: 0 }, ['tangent']);
    expect(tangent?.type).toBe('tangent');
    expect(Math.hypot(tangent!.point.x - 20, tangent!.point.y)).toBeCloseTo(5, 4);
  });

  it('cancels the current drawing on ESC/right button', () => {
    const machine = new InteractionMachine();
    machine.onActivate('rect');
    machine.onPoint({ x: 0, y: 0 }, context());
    machine.onCancel();
    expect(machine.state.pendingPts).toHaveLength(0);
    expect(machine.state.previewElements).toHaveLength(0);
    expect(machine.onOption('ESC').cancel).toBe(true);
  });
});
