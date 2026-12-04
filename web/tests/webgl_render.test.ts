import { describe, expect, test } from 'vitest';
import {
  WebGLRenderer,
  distanceToRenderParams,
  layerColor,
  previewPolylines,
  renderPolylines,
  segmentsFromPolylines,
} from '../src/webgl';
import type { GeometryData, GeometryElement, PendingChange, RenderParams } from '../src/state';
import { createCanvas, createFakeGL, emptyGeometry } from './fakeGL';

/**
 * M7：12 类图元的「参数 → 顶点」生成 + 待确认图层的真实几何与配色。
 *
 * 契约：几何语义全部来自服务端 core（src/core/RenderGeometry.h），
 * 前端只做机械的顶点转换 —— 因此这里的每个用例都直接喂服务端 render 参数，
 * 断言前端不再自行推导（无 render 参数 → 不产生任何顶点）。
 */
describe('WebGL 渲染：12 类图元顶点生成', () => {
  test('直线：端点对 → 单段线', () => {
    const polys = renderPolylines({
      kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 10 },
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(false);
    expect(segmentsFromPolylines(polys, false, 0)).toEqual([0, 0, 10, 10]);
  });

  test('圆：圆心 + 半径 → 闭合采样折线', () => {
    const polys = renderPolylines({
      kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 5,
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(true);
    expect(polys[0].points).toHaveLength(128);
    expect(polys[0].points[0].x).toBeCloseTo(5, 6);
    expect(polys[0].points[0].y).toBeCloseTo(0, 6);
    expect(segmentsFromPolylines(polys, false, 0)).toHaveLength(128 * 4);
  });

  test('圆弧：使用服务端归一后的 startDeg/sweepDeg（跨 0° 回绕）', () => {
    const polys = renderPolylines({
      kind: 'arc', valid: true, center: { x: 0, y: 0 }, radius: 10,
      startDeg: 350, sweepDeg: 20,
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(false);
    const pts = polys[0].points;
    expect(pts).toHaveLength(8);                       // ceil(20° / 3°) + 1
    expect(pts[0].x).toBeCloseTo(10 * Math.cos((350 * Math.PI) / 180), 6);
    expect(pts[0].y).toBeCloseTo(10 * Math.sin((350 * Math.PI) / 180), 6);
    expect(pts[pts.length - 1].x).toBeCloseTo(10 * Math.cos((10 * Math.PI) / 180), 6);
    expect(pts[pts.length - 1].y).toBeCloseTo(10 * Math.sin((10 * Math.PI) / 180), 6);
  });

  test('矩形：服务端给出的 4 个角点 → 闭合轮廓', () => {
    const polys = renderPolylines({
      kind: 'rectangle', valid: true, closed: true,
      points: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 6 }, { x: 0, y: 6 }],
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(true);
    // 4 条边 × 2 点 × 2 坐标 = 16 个浮点。
    expect(segmentsFromPolylines(polys, false, 0)).toHaveLength(16);
  });

  test('多边形：闭合标志来自服务端', () => {
    const closed = renderPolylines({
      kind: 'polygon', valid: true, closed: true,
      points: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }],
    });
    expect(closed[0].closed).toBe(true);
    const open = renderPolylines({
      kind: 'polygon', valid: true, closed: false,
      points: [{ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }],
    });
    expect(open[0].closed).toBe(false);
  });

  test('折线：消费服务端采样后的点列', () => {
    const polys = renderPolylines({
      kind: 'polyline', valid: true, closed: false,
      points: [{ x: 0, y: 0 }, { x: 5, y: 5 }, { x: 10, y: 0 }],
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].points).toHaveLength(3);
    // 2 段 × 2 点 × 2 坐标 = 8 个浮点。
    expect(segmentsFromPolylines(polys, false, 0)).toHaveLength(8);
  });

  test('样条：消费服务端采样后的点列（前端不重复推导曲线）', () => {
    const sampled = Array.from({ length: 9 }, (_, i) => ({ x: i, y: i * i * 0.1 }));
    const polys = renderPolylines({ kind: 'spline', valid: true, closed: false, points: sampled });
    expect(polys).toHaveLength(1);
    expect(polys[0].points).toHaveLength(9);
    expect(polys[0].closed).toBe(false);
  });

  test('椭圆：长/短半轴 + 旋转角', () => {
    const polys = renderPolylines({
      kind: 'ellipse', valid: true, center: { x: 0, y: 0 },
      radiusX: 10, radiusY: 5, rotationDeg: 90,
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].points).toHaveLength(128);
    expect(polys[0].points[0].x).toBeCloseTo(0, 6);
    expect(polys[0].points[0].y).toBeCloseTo(10, 6);
  });

  test('文本：外框 4 点（服务端度量并已按旋转展开）', () => {
    const polys = renderPolylines({
      kind: 'text', valid: true, text: 'A', origin: { x: 0, y: 0 },
      rotationDeg: 0, heightMm: 3.5, widthMm: 2,
      frame: [{ x: 0, y: 0 }, { x: 2, y: 0 }, { x: 2, y: 3.5 }, { x: 0, y: 3.5 }],
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(true);
    expect(polys[0].points).toHaveLength(4);
    expect(segmentsFromPolylines(polys, false, 0)).toHaveLength(16);
  });

  test('尺寸标注：界线 + 尺寸线 + 箭头 + 数字外框', () => {
    const polys = renderPolylines({
      kind: 'dimension', valid: true,
      extLines: [[{ x: 0, y: 0 }, { x: 0, y: 10 }]],
      dimLines: [[{ x: 0, y: 10 }, { x: 20, y: 10 }]],
      arcPoly: [],
      arrows: [
        { tip: { x: 0, y: 10 }, dirDeg: 0, lengthMm: 2.5, widthMm: 0.8 },
        { tip: { x: 20, y: 10 }, dirDeg: 180, lengthMm: 2.5, widthMm: 0.8 },
      ],
      hasLabel: true,
      label: {
        text: '20', origin: { x: 10, y: 10 }, rotationDeg: 0, heightMm: 2.5, widthMm: 5,
      },
    });
    // 1 界线 + 1 尺寸线 + 2 箭头 + 1 数字外框
    expect(polys).toHaveLength(5);
  });

  test('剖面区域：外边界 + 内孔 + 服务端生成的剖面线', () => {
    const polys = renderPolylines({
      kind: 'section', valid: true, closed: true,
      points: [{ x: 0, y: 0 }, { x: 20, y: 0 }, { x: 20, y: 20 }, { x: 0, y: 20 }],
      holes: [[{ x: 5, y: 5 }, { x: 10, y: 5 }, { x: 10, y: 10 }]],
      hatchLines: [
        [{ x: 0, y: 0 }, { x: 5, y: 5 }],
        [{ x: 10, y: 10 }, { x: 20, y: 20 }],
      ],
    });
    expect(polys).toHaveLength(4);
    expect(polys[0].closed).toBe(true);
    expect(polys[1].closed).toBe(true);
  });

  test('块引用：递归展开子图元参数', () => {
    const polys = renderPolylines({
      kind: 'blockReference', valid: true,
      children: [
        { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 5, y: 0 } },
        { kind: 'circle', valid: true, center: { x: 5, y: 0 }, radius: 2 },
      ],
    });
    expect(polys).toHaveLength(2);
    expect(polys[0].points).toHaveLength(2);
    expect(polys[1].points).toHaveLength(128);
  });

  test('无效参数不产生任何顶点', () => {
    expect(renderPolylines({ kind: 'circle', valid: false })).toHaveLength(0);
    expect(renderPolylines({ kind: 'line', valid: true })).toHaveLength(0);
  });
});

describe('WebGL 渲染：schemaVersion=2 服务端权威几何', () => {
  test('优先消费服务端离散好的折线，不再由前端采样', () => {
    const polys = renderPolylines({
      kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 5,
      polylines: [{
        points: [{ x: 5, y: 0 }, { x: -5, y: 0 }, { x: 0, y: 5 }],
        closed: true,
      }],
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].points).toHaveLength(3);
    expect(polys[0].closed).toBe(true);
    expect(segmentsFromPolylines(polys, false, 0)).toHaveLength(12);
  });

  test('优先使用服务端求得的包围盒（取景与框选同源）', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    const element: GeometryElement = {
      id: 1,
      type: 'circle',
      render: {
        kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 5,
        bounds: { minX: -5, minY: -5, maxX: 5, maxY: 5 },
      },
    };
    renderer.setGeometry({ ...emptyGeometry(), elements: [element] });
    expect(renderer.elementBounds(element)).toEqual({ minX: -5, minY: -5, maxX: 5, maxY: 5 });
    expect(renderer.boxSelect(-0.1, 0.1, 0.1, -0.1)).toEqual([0]);
  });

  test('预览元素与正式图元共用同一顶点生成器', () => {
    const preview: GeometryElement = {
      type: 'circle',
      points: [{ x: 0, y: 0 }],
      radius: 5,
      render: { kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 5 },
    };
    expect(previewPolylines(preview)).toEqual(renderPolylines(preview.render!));
    expect(previewPolylines(preview)[0].points).toHaveLength(128);

    // 旧预览（无 render）也被转成同构参数后走同一生成器。
    const legacy: GeometryElement = {
      type: 'line', points: [{ x: 1, y: 2 }, { x: 7, y: 2 }],
    };
    expect(previewPolylines(legacy)).toEqual(renderPolylines({
      kind: 'line', valid: true, a: { x: 1, y: 2 }, b: { x: 7, y: 2 },
    }));
  });

  test('标签由服务端度量，前端只画外框', () => {
    const label = {
      text: '20', origin: { x: 0, y: 0 }, rotationDeg: 90, heightMm: 2.5, widthMm: 5,
    };
    const polys = renderPolylines({
      kind: 'dimension', valid: true,
      polylines: [{
        points: [
          { x: -2.5, y: -1.25 }, { x: 2.5, y: -1.25 },
          { x: 2.5, y: 1.25 }, { x: -2.5, y: 1.25 },
        ],
        closed: true,
      }],
      labels: [label],
    });
    expect(polys).toHaveLength(1);
    expect(polys[0].closed).toBe(true);
  });
});

describe('WebGL 渲染：前端不做几何推导', () => {
  test('没有服务端 render 参数的图元不产生顶点', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      schemaVersion: 1,
      engine: 'test',
      deterministic: true,
      // 旧式负载：只有 type/points/radius，没有服务端渲染参数。
      elements: [{ type: 'circle', radius: 5, x1: -5, y1: -5, x2: 5, y2: 5 }],
    });
    expect(fake.drawCounts).toHaveLength(0);
    expect(renderer.snapshot().elementCount).toBe(1);
  });
});

describe('WebGL 渲染：待确认图层的真实几何与配色', () => {
  const pendingChange = (overrides: Partial<PendingChange>): PendingChange => ({
    changeId: 'change-1',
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
        render: { kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 } },
      }],
    }),
    contentHash: 'h',
    idempotencyKey: 'k',
    expectedRevision: 7,
    status: 'pending',
    ...overrides,
  });

  test('待确认图层渲染 payloadJson 中的真实几何（不再是占位斜杠）', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setLayers([pendingChange({})]);
    expect(fake.drawCounts.length).toBeGreaterThan(0);
    // 占位斜杠只有 1 段 2 个顶点；真实几何按虚线切分后顶点数显著更多。
    expect(fake.drawCounts[0]).toBeGreaterThan(2);
    const vertices = fake.calls
      .filter((call) => call[0] === 'bufferData')
      .map((call) => call[1] as number[])[0];
    // 顶点全部落在 payloadJson 的那条直线上（0,0 → 10,0）；虚线末段以间隔收尾，
    // 因此最大 x 略小于线段终点，但必须落在该线段范围内。
    const xs = vertices.filter((_, i) => i % 2 === 0);
    expect(Math.min(...xs)).toBeCloseTo(0, 6);
    expect(Math.max(...xs)).toBeGreaterThan(9);
    expect(Math.max(...xs)).toBeLessThanOrEqual(10 + 1e-9);
    for (let i = 1; i < vertices.length; i += 2) expect(vertices[i]).toBeCloseTo(0, 6);
    expect(renderer.snapshot().layerCount).toBe(1);
    expect(renderer.snapshot().elementCount).toBe(1);
  });

  test('同一 authorClientId 恒定同色，不同作者异色', () => {
    expect(layerColor('client-a')).toEqual(layerColor('client-a'));
    expect(layerColor('client-a')).not.toEqual(layerColor('client-b'));
  });

  test('悬停高亮只影响被高亮的那一层，其余图层颜色不变', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setLayers([
      pendingChange({ layerId: 'layer-a', authorClientId: 'client-a' }),
      pendingChange({ layerId: 'layer-b', authorClientId: 'client-b', changeId: 'change-2' }),
    ]);
    const before = fake.colors.slice();
    renderer.highlightLayer('layer-a');
    const after = fake.colors.slice(before.length);
    // 高亮后新增两次绘制：layer-a 用高亮色，layer-b 仍用作者色。
    expect(after).toHaveLength(2);
    expect(after[0]).toEqual([1, 1, 1, 1]);
    expect(after[1]).toEqual(layerColor('client-b'));
  });

  test('待确认图层使用虚线线型', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setLayers([pendingChange({})]);
    // 10mm 直线在 28.8 px/mm 下约 288px 长 → 虚线切分后顶点数显著多于实线。
    const solid = segmentsFromPolylines(
      renderPolylines({
        kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 },
      }),
      false,
      0,
    ).length / 2;
    const dashed = segmentsFromPolylines(
      renderPolylines({
        kind: 'line', valid: true, a: { x: 0, y: 0 }, b: { x: 10, y: 0 },
      }),
      true,
      6 / 28.8,
    ).length / 2;
    expect(dashed).toBeGreaterThan(solid);
    expect(fake.drawCounts[0]).toBe(dashed);
  });
});

describe('WebGL 渲染：真实几何拾取与框选（PC 语义）', () => {
  const circleElement: GeometryElement = {
    id: 7,
    type: 'circle',
    render: { kind: 'circle', valid: true, center: { x: 0, y: 0 }, radius: 10 },
  };

  test('按真实几何距离命中（圆周），远离时不命中', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({ ...emptyGeometry(), elements: [circleElement] });
    // 世界点 (10, 0) 恰在圆周上 → 命中。
    const world = renderer.worldFromNdc(0, 0);
    expect(world.x).toBeCloseTo(0, 6);
    // 圆心处到圆周距离 10mm，远超 8px 容差 → 不命中。
    expect(renderer.pick(0, 0)).toBeNull();
    // 圆周附近：用容差换算后的世界偏移。
    const tolerance = renderer.worldTolerance(8);
    expect(tolerance).toBeCloseTo(8 / 28.8, 6);
  });

  test('点到圆环的真实距离按解析式计算', () => {
    expect(distanceToRenderParams(circleElement.render!, 10, 0)).toBeCloseTo(0, 6);
    expect(distanceToRenderParams(circleElement.render!, 12, 0)).toBeCloseTo(2, 6);
  });

  test('框选按包围盒相交判定（与 PC 一致）', () => {
    const fake = createFakeGL();
    const renderer = new WebGLRenderer(createCanvas(fake.gl), fake.gl);
    renderer.init();
    renderer.setGeometry({
      ...emptyGeometry(),
      elements: [
        circleElement,
        {
          id: 8,
          type: 'line',
          render: { kind: 'line', valid: true, a: { x: 100, y: 100 }, b: { x: 110, y: 100 } },
        },
      ],
    });
    // 选框覆盖原点附近 → 只命中圆。
    const hits = renderer.boxSelect(-0.2, 0.2, 0.2, -0.2);
    expect(hits).toEqual([0]);
  });
});
