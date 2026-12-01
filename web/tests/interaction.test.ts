import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { describe, expect, it } from 'vitest';
import { InteractionMachine, type InteractionContext } from '../src/interaction';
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
