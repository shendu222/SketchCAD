import { describe, expect, it } from 'vitest';
import {
  commandEntries,
  commandsByCategory,
  evaluateFeature,
  featureEntries,
  featuresByGroup,
  filterCommands,
  fuzzyScore,
} from '../src/menu';
import type { MenuModel } from '../src/menu';

const empty: MenuModel = { elements: [], selection: [] };
const line = (id: number): { id: number; type: string } => ({ id, type: 'line' });
const circle = (id: number): { id: number; type: string } => ({ id, type: 'circle' });

describe('M4 menu single source of truth', () => {
  it('feature catalog mirrors PC FeatureMenu (32 entries)', () => {
    expect(featureEntries).toHaveLength(32);
    expect(featureEntries[0].id).toBe('CenterLine');
    expect(featureEntries[31].id).toBe('BatchSign');
  });

  it('command catalog mirrors PC command_catalog.json (224 entries)', () => {
    expect(commandEntries).toHaveLength(224);
  });

  it('groups features by group like PC submenus', () => {
    const groups = featuresByGroup();
    expect(groups.has('中心线 (P1)')).toBe(true);
    expect(groups.get('中心线 (P1)')).toHaveLength(10);
    expect(groups.has('扩展工具 (P9)')).toBe(true);
  });

  it('groups commands by category', () => {
    const groups = commandsByCategory();
    expect(groups.has('绘图')).toBe(true);
    expect(groups.has('修改')).toBe(true);
  });
});

describe('M4 evaluateFeature admission', () => {
  it('Gear and fasteners are unconditional', () => {
    expect(evaluateFeature(empty, 'Gear').enabled).toBe(true);
    expect(evaluateFeature(empty, 'FastenerBolt').enabled).toBe(true);
    expect(evaluateFeature(empty, 'VariableTable').enabled).toBe(true);
  });

  it('CircleMark requires a selected circle with PC-consistent reason', () => {
    const disabled = evaluateFeature(empty, 'CircleMark');
    expect(disabled.enabled).toBe(false);
    expect(disabled.reason).toContain('圆');
    const enabled = evaluateFeature({ elements: [circle(1)], selection: [1] }, 'CircleMark');
    expect(enabled.enabled).toBe(true);
  });

  it('CornerCenterLine requires two selected lines', () => {
    expect(evaluateFeature({ elements: [line(1)], selection: [1] }, 'CornerCenterLine').enabled).toBe(false);
    expect(
      evaluateFeature({ elements: [line(1), line(2)], selection: [1, 2] }, 'CornerCenterLine').enabled,
    ).toBe(true);
  });

  it('SectionProps requires exactly one closed profile', () => {
    const multi = evaluateFeature(
      { elements: [circle(1), circle(2)], selection: [1, 2] },
      'SectionProps',
    );
    expect(multi.enabled).toBe(false);
    expect(multi.reason).toContain('恰好');
    expect(
      evaluateFeature({ elements: [circle(1)], selection: [1] }, 'SectionProps').enabled,
    ).toBe(true);
  });

  it('SplitDrawing requires non-empty drawing', () => {
    expect(evaluateFeature(empty, 'SplitDrawing').enabled).toBe(false);
    expect(
      evaluateFeature({ elements: [line(1)], selection: [] }, 'SplitDrawing').enabled,
    ).toBe(true);
  });
});

describe('M4 command palette fuzzy matching', () => {
  const entry = (name: string, zhName = '', aliases: string[] = []): Parameters<typeof fuzzyScore>[1] =>
    ({ name, zhName, category: '', summary: '', shortcut: '', aliases });

  it('exact name match scores highest (200)', () => {
    expect(fuzzyScore('line', entry('line', '直线'))).toBe(200);
  });

  it('prefix match scores 120', () => {
    expect(fuzzyScore('li', entry('line'))).toBe(120);
  });

  it('substring match scores base (100)', () => {
    expect(fuzzyScore('ine', entry('line'))).toBe(100);
  });

  it('zhName channel matches', () => {
    expect(fuzzyScore('直线', entry('line', '直线'))).toBe(180);
  });

  it('filters and sorts by score desc', () => {
    const entries = [entry('circle', '圆'), entry('line', '直线'), entry('xline', '构造线')];
    const result = filterCommands('line', entries);
    expect(result[0].name).toBe('line');
    expect(result.some((e) => e.name === 'xline')).toBe(true);
  });
});
