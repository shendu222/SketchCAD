// M6 测试：文档模型契约、版本守卫、差分撤销栈、图层隔离、三输入 undo/redo 一致性。
// 契约基准：PC SketchModel.cpp:3913-3986（toDrawingJson/applyDrawingJson）、
// UndoDelta.h:37-90、Layer.h:17-58。
import { describe, expect, it, vi } from 'vitest';
import type { ApiClient } from '../src/api';
import { AppStore, type GeometryData } from '../src/state';
import { mountApp } from '../src/ui';
import { createStubRenderer } from './fakeGL';
import {
  DOCUMENT_OPTIONAL_KEYS,
  DOCUMENT_TOP_LEVEL_KEYS,
  applyDeltas,
  assignElementsToLayer,
  buildDocumentModel,
  canonicalJson,
  defaultDocumentAux,
  diffElements,
  emptyDocument,
  elementsOnLayer,
  envelopeToDocumentElement,
  makePendingLayerMeta,
  roundTripDocument,
  validateDocument,
  type DocumentElement,
  type DocumentModel,
} from '../src/document';
import { DocumentUndoStack } from '../src/undoStack';

// ---- PC toDrawingJson 形态的样张（顶层键与 SketchModel.cpp:3913-3941 一致）----
function pcSampleDocument(): DocumentModel {
  return {
    app: 'SketchCAD',
    formatVersion: 1,
    scaleRatio: 1,
    ltscale: 1,
    elements: [
      { id: 1, type: 'Line', pts: [{ x: 1, y: 1 }, { x: 3, y: 1 }], layer: 'A', color: '#000000', lineStyle: 0, lineWidth: 0.5 },
      { id: 2, type: 'Circle', pts: [{ x: 5, y: 5 }], radius: 5, layer: 'B', lineStyle: 1 },
      { id: 3, type: 'Text', pts: [{ x: 0, y: 10 }], text: 'A5', layer: 'A' },
    ],
    layers: [
      { name: '0', color: '#1A1D28', lineWidth: 1.0, lineStyle: 0, visible: true, locked: false },
      { name: 'A', color: '#ff0000', lineWidth: 0.5, lineStyle: 0, visible: true, locked: false, code: '01', standardName: '粗实线' },
      { name: 'B', color: '#00ff00', lineWidth: 0.25, lineStyle: 1, visible: true, locked: false, frozen: false, plot: true, alpha: 1 },
    ],
    blocks: [],
    textStyles: [],
    dimStyles: [],
    savedFilters: [],
    layouts: [],
    currentLayout: '',
    units: { type: 'mm' },
    limits: { maxX: 100, maxY: 100 },
    snapConfig: {},
    trackConfig: {},
    constraints: [],
    params: {},
    properties: {},
  };
}

describe('M6 document model contract (PC toDrawingJson alignment)', () => {
  it('top-level key table matches PC toDrawingJson (19 unconditional + 2 conditional)', () => {
    // PC SketchModel.cpp:3913-3941：无条件写出的 19 个键
    expect([...DOCUMENT_TOP_LEVEL_KEYS].sort()).toEqual([
      'app', 'blocks', 'constraints', 'currentLayout', 'dimStyles', 'elements',
      'formatVersion', 'layouts', 'limits', 'layers', 'ltscale', 'params',
      'properties', 'savedFilters', 'scaleRatio', 'snapConfig', 'textStyles',
      'trackConfig', 'units',
    ].sort());
    expect(DOCUMENT_TOP_LEVEL_KEYS).toHaveLength(19);
    // 条件键：sheet（hasSheetSpec_）/ bom（非空）
    expect([...DOCUMENT_OPTIONAL_KEYS].sort()).toEqual(['bom', 'sheet']);
    // 样张顶层键 = 19 无条件键（无 sheet/bom 时）
    expect(Object.keys(pcSampleDocument()).sort()).toEqual([...DOCUMENT_TOP_LEVEL_KEYS].sort());
  });

  it('PC-format sample document validates with formatVersion=1', () => {
    expect(validateDocument(pcSampleDocument())).toEqual({ ok: true });
  });

  it('rejects formatVersion != 1 explicitly (no forced parse)', () => {
    const doc = { ...pcSampleDocument(), formatVersion: 2 };
    const result = validateDocument(doc);
    expect(result.ok).toBe(false);
    if (!result.ok) expect(result.error).toContain('formatVersion=2');
  });

  it('reports conflict when formatVersion and schemaVersion disagree', () => {
    const doc = { ...pcSampleDocument(), schemaVersion: 2 };
    const result = validateDocument(doc);
    expect(result.ok).toBe(false);
    if (!result.ok) expect(result.error).toContain('冲突');
  });

  it('accepts legacy documents without a version key (missing key = old file)', () => {
    const { formatVersion: _drop, ...legacy } = pcSampleDocument();
    expect(validateDocument(legacy)).toEqual({ ok: true });
  });

  it('rejects non-numeric version field', () => {
    const doc = { ...pcSampleDocument(), formatVersion: 'v1' };
    const result = validateDocument(doc);
    expect(result.ok).toBe(false);
    if (!result.ok) expect(result.error).toContain('无法识别');
  });

  it('roundTrip preserves every field (deep equal, no silent drop)', () => {
    const doc = pcSampleDocument();
    expect(roundTripDocument(doc)).toEqual(doc);
  });

  it('roundTrip preserves unknown top-level and element fields', () => {
    const doc = {
      ...pcSampleDocument(),
      futureFeature: { enabled: true }, // 未知顶层键
    } as DocumentModel;
    (doc.elements[0] as unknown as Record<string, unknown>).futureElField = 42; // 未知图元字段
    const back = roundTripDocument(doc);
    expect((back as unknown as Record<string, unknown>).futureFeature).toEqual({ enabled: true });
    expect((back.elements[0] as unknown as Record<string, unknown>).futureElField).toBe(42);
  });

  it('keeps element type / size / coordinates / layer attribution through the contract', () => {
    const doc = pcSampleDocument();
    const line = doc.elements.find((e) => e.type === 'Line')!;
    expect(line.pts).toEqual([{ x: 1, y: 1 }, { x: 3, y: 1 }]); // 坐标
    expect(line.layer).toBe('A');                                // 图层归属
    const circle = doc.elements.find((e) => e.type === 'Circle')!;
    expect(circle.pts).toEqual([{ x: 5, y: 5 }]);                 // 圆心
    expect(circle.radius).toBe(5);                                // 尺寸
    expect(circle.layer).toBe('B');
    const text = doc.elements.find((e) => e.type === 'Text')!;
    expect(text.text).toBe('A5');
    expect(validateDocument(roundTripDocument(doc))).toEqual({ ok: true });
  });

  it('A/B layers are isolated: per-layer queries and assignment never cross-write', () => {
    const doc = pcSampleDocument();
    // 按层查询互不串层（PC Layer.h:17-24：只遍历 e.layer === 该层的图元）
    expect(elementsOnLayer(doc, 'A').map((e) => e.id).sort()).toEqual([1, 3]);
    expect(elementsOnLayer(doc, 'B').map((e) => e.id)).toEqual([2]);
    // 把 A 层图元 1 移入 B 层：只改该图元归属，保留原有属性，A/B 其余图元不受影响
    const moved = assignElementsToLayer(doc.elements, [1], 'B');
    const el1 = moved.find((e) => e.id === 1)!;
    expect(el1.layer).toBe('B');
    expect(el1.color).toBe('#000000'); // 原属性保留（adoptStyle=false 语义）
    expect(el1.pts).toEqual([{ x: 1, y: 1 }, { x: 3, y: 1 }]);
    expect(moved.find((e) => e.id === 3)!.layer).toBe('A'); // A 层其余不动
    expect(moved.find((e) => e.id === 2)!.layer).toBe('B'); // B 层原有不动
    expect(elementsOnLayer({ elements: moved }, 'A').map((e) => e.id)).toEqual([3]);
    expect(elementsOnLayer({ elements: moved }, 'B').map((e) => e.id).sort()).toEqual([1, 2]);
  });

  it('diffElements classifies Added / Removed / Modified by id + canonical bytes', () => {
    const before: DocumentElement[] = [
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 1, y: 0 }] },
      { id: 2, type: 'Line', pts: [{ x: 0, y: 1 }, { x: 1, y: 1 }] },
    ];
    const after: DocumentElement[] = [
      { id: 3, type: 'Circle', pts: [{ x: 9, y: 9 }], radius: 1 },
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 5, y: 0 }] },
    ];
    const deltas = diffElements(before, after);
    // Removed 的 index = 源态序位；Added/Modified 的 index = 结果态序位（PC ElementDelta 约定）
    expect(deltas.find((d) => d.op === 'Removed')).toMatchObject({ id: 2, index: 1 });
    expect(deltas.find((d) => d.op === 'Added')).toMatchObject({ id: 3, index: 0 });
    expect(deltas.find((d) => d.op === 'Modified')).toMatchObject({ id: 1, index: 1 });
    // 字段序不同但语义相同的图元不产生 Modified（canonical 比较）
    const reordered: DocumentElement[] = [{ id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 5, y: 0 }] }];
    const shuffled: DocumentElement[] = [
      { id: 1, pts: [{ x: 0, y: 0 }, { x: 5, y: 0 }], type: 'Line' },
    ];
    expect(canonicalJson(reordered[0])).toBe(canonicalJson(shuffled[0]));
    expect(diffElements(reordered, shuffled)).toHaveLength(0);
  });

  it('applyDeltas forward reproduces the result state (PC applyElementDeltas contract)', () => {
    const before: DocumentElement[] = [
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 1, y: 0 }] },
      { id: 2, type: 'Line', pts: [{ x: 0, y: 1 }, { x: 1, y: 1 }] },
    ];
    const after: DocumentElement[] = [
      { id: 3, type: 'Circle', pts: [{ x: 9, y: 9 }], radius: 1 },
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 5, y: 0 }] },
    ];
    const deltas = diffElements(before, after);
    // 正向 = 结果态（含 z 序）——PC 差分契约的主路径
    expect(applyDeltas(before, deltas, true)).toEqual(after);
    // 位置稳定的变更双向无损（顺序漂移的反向重放是差分重放的已知边界，
    // undo/redo 主路径由快照恢复兜底，见 undoStack.DocumentStep 注释）
    const stableBefore: DocumentElement[] = [
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 1, y: 0 }] },
      { id: 2, type: 'Circle', pts: [{ x: 5, y: 5 }], radius: 1 },
    ];
    const stableAfter: DocumentElement[] = [
      { id: 1, type: 'Line', pts: [{ x: 0, y: 0 }, { x: 9, y: 0 }] },
      { id: 2, type: 'Circle', pts: [{ x: 5, y: 5 }], radius: 1 },
      { id: 4, type: 'Text', pts: [{ x: 1, y: 1 }], text: 't' },
    ];
    const stableDeltas = diffElements(stableBefore, stableAfter);
    expect(applyDeltas(stableBefore, stableDeltas, true)).toEqual(stableAfter);
    expect(applyDeltas(stableAfter, stableDeltas, false)).toEqual(stableBefore);
  });
});

describe('M6 differential undo stack (PC UndoDelta alignment)', () => {
  it('undo/redo behaves identically for canvas, menu and command-line inputs', () => {
    const aux = defaultDocumentAux();
    const before = { elements: [] as { id: number }[], aux };
    const mid = { elements: [{ id: 1 }], aux };
    const more = { elements: [{ id: 1 }, { id: 2 }], aux };
    for (const source of ['canvas', 'menu', 'command-line'] as const) {
      const stack = new DocumentUndoStack<{ id: number }>();
      stack.push(`step-${source}`, source, before, mid);
      expect(stack.canUndo).toBe(true);
      const undone = stack.undo(mid);
      expect(undone).not.toBeNull();
      expect(undone!.elements).toEqual([]);
      expect(stack.canRedo).toBe(true);
      const redone = stack.redo(undone!);
      expect(redone!.elements).toEqual([{ id: 1 }]);
      // 新步骤使 redo 失效（标准撤销语义）
      stack.push(`step2-${source}`, source, mid, more);
      expect(stack.canRedo).toBe(false);
      expect(stack.canUndo).toBe(true);
    }
  });

  it('locks after submission (no unilateral undo) and resets after confirmation', () => {
    const aux = defaultDocumentAux();
    const a = { elements: [] as { id: number }[], aux };
    const b = { elements: [{ id: 1 }], aux };
    const stack = new DocumentUndoStack<{ id: number }>();
    stack.push('draw', 'canvas', a, b);
    stack.lock('pending change submitted');
    expect(stack.locked).toBe(true);
    expect(stack.canUndo).toBe(false);
    expect(stack.undo(b)).toBeNull();
    stack.push('ignored while locked', 'menu', b, a);
    expect(stack.canUndo).toBe(false);
    stack.reset();
    expect(stack.locked).toBe(false);
    expect(stack.canUndo).toBe(false);
    // 之后的新本地步骤可继续推栈撤销
    const c = { elements: [{ id: 2 }], aux };
    stack.push('new local step', 'canvas', b, c);
    expect(stack.canUndo).toBe(true);
    expect(stack.undo(c)!.elements).toEqual([{ id: 1 }]);
  });

  it('deduplicates empty changes (PC DeltaRecord.empty semantics)', () => {
    const aux = defaultDocumentAux();
    const s1 = { elements: [{ id: 1 }], aux };
    const stack = new DocumentUndoStack<{ id: number }>();
    stack.push('no-op', 'menu', s1, { ...s1 });
    expect(stack.canUndo).toBe(false);
  });
});

describe('M6 envelope mapping and pending layer metadata', () => {
  it('maps render envelope fields to PC Element fields (points→pts, layerId→layer)', () => {
    const el = envelopeToDocumentElement({
      id: 7,
      type: 'Circle',
      layerId: 'A',
      name: 'c7',
      points: [{ x: 5, y: 5 }, { x: 10, y: 5 }],
      radius: 5,
      text: undefined,
    });
    expect(el).toEqual({ id: 7, type: 'Circle', layer: 'A', name: 'c7', pts: [{ x: 5, y: 5 }, { x: 10, y: 5 }], radius: 5 });
  });

  it('buildDocumentModel covers PC top-level keys with formatVersion=1', () => {
    const doc = buildDocumentModel({
      elements: [{ id: 1, type: 'Line', layerId: '0', points: [{ x: 0, y: 0 }, { x: 1, y: 0 }] }],
    });
    expect(doc.formatVersion).toBe(1);
    expect(doc.app).toBe('SketchCAD');
    for (const key of DOCUMENT_TOP_LEVEL_KEYS) {
      expect(key in doc, `missing top-level key: ${key}`).toBe(true);
    }
    expect(validateDocument(doc)).toEqual({ ok: true });
    expect(doc.elements[0].pts).toEqual([{ x: 0, y: 0 }, { x: 1, y: 0 }]);
    expect(doc.elements[0].layer).toBe('0');
  });

  it('pending layer meta is per-client with author identity, color and line style', () => {
    const a = makePendingLayerMeta('client-web-a', 'u1', 'alice', 3);
    const b = makePendingLayerMeta('client-web-b', 'u2', 'bob', 1);
    expect(a.layerId).toBe('pending-client-web-a');
    expect(b.layerId).toBe('pending-client-web-b');
    expect(a).toMatchObject({ authorUserId: 'u1', authorClientId: 'client-web-a', displayName: 'alice', elementCount: 3 });
    expect(b).toMatchObject({ authorUserId: 'u2', authorClientId: 'client-web-b', displayName: 'bob', elementCount: 1 });
    // 独立层：layerId / 作者身份互不混写
    expect(a.layerId).not.toBe(b.layerId);
    // color/lineStyle 字段存在且 lineStyle 用 PC 整数枚举（Solid=0）
    expect(typeof a.color).toBe('string');
    expect(a.lineStyle).toBe(0);
    // 同一客户端幂等（重复提交不产生第二层）
    expect(makePendingLayerMeta('client-web-a', 'u1', 'alice', 9).layerId).toBe(a.layerId);
  });

  it('emptyDocument is a valid formatVersion=1 skeleton with default layer 0', () => {
    const doc = emptyDocument();
    expect(validateDocument(doc)).toEqual({ ok: true });
    expect(doc.layers).toEqual([{ name: '0' }]);
    expect(doc.elements).toEqual([]);
  });
});

// ---- 全链路集成：mountApp + fakeApi，验证 undo/redo 对三类输入行为一致，
// ---- 以及「提交锁定 / 确认重置」的协同边界（正式版本后不允许单方撤销）。----
const drawnElement = {
  id: 1,
  type: 'Circle',
  layerId: '0',
  radius: 5,
  points: [{ x: 0, y: 0 }, { x: 10, y: 0 }],
  render: { kind: 'circle', center: { x: 5, y: 5 }, radius: 5 },
};

function fullFakeApi(): ApiClient {
  const geometry = (elements: unknown[]): GeometryData =>
    ({ schemaVersion: 1, engine: 'test', deterministic: true, elements }) as GeometryData;
  const pendingChange = {
    changeId: 'c1',
    layerId: 'pending-client-web-a',
    authorUserId: 'u1',
    authorClientId: 'client-web-a',
    clientId: 'client-web-a',
    payloadJson: '{}',
    contentHash: 'h',
    idempotencyKey: 'k',
    expectedRevision: 7,
    status: 'pending',
  };
  return {
    login: vi.fn(async () => ({ token: 't', userId: 'u1', role: 'editor' })),
    setToken: vi.fn(),
    listCommands: vi.fn(async () => ({ count: 2, commands: ['circle', 'stdpart'] })),
    executeCommand: vi.fn(async () => ({ geometry: geometry([drawnElement]) })),
    parsePoint: vi.fn(async () => ({ point: { x: 0, y: 0 } })),
    aiComplete: vi.fn(async () => ({ source: 'bare_command', command: '' })),
    standardPartTemplates: vi.fn(async () => ({ catalogVersion: '1', categoryCount: 1 })),
    createSession: vi.fn(async () => ({})),
    getSession: vi.fn(async () => ({ revision: 7, mainClientId: 'client-web-a', mainUserId: 'u1' })),
    getVersion: vi.fn(async () => ({ geometryJson: JSON.stringify(geometry([])), contentHash: 'h' })),
    saveDocument: vi.fn(async () => ({})),
    listVersions: vi.fn(async () => ({ count: 0, versions: [] })),
    versionDiff: vi.fn(async () => ({ identical: true })),
    permissionMatrix: vi.fn(async () => ({ matrix: {}, userRole: 'editor' })),
    sessionRole: vi.fn(async () => ({
      role: 'editor', isMainClient: true, canConfirm: true, canReject: true,
      canTransfer: true, canSubmit: true, canSave: true, canExport: true,
    })),
    queryAudit: vi.fn(async () => ({ count: 0, records: [] })),
    listPendingChanges: vi.fn(async () => ({ count: 1, changes: [pendingChange] })),
    submitChange: vi.fn(async () => ({})),
    confirmChange: vi.fn(async () => ({})),
    rejectChange: vi.fn(async () => ({})),
    transferMainClient: vi.fn(async () => ({})),
    exportVersion: vi.fn(async () => ({ status: 'ok' })),
    getPresence: vi.fn(async () => ({ members: [], cursors: [], selections: [], drafts: [] })),
    publishPresence: vi.fn(async () => ({})),
    publishDraft: vi.fn(async () => ({})),
  } as unknown as ApiClient;
}

function mountFull() {
  sessionStorage.clear();
  document.body.innerHTML = '<div id="root"></div>';
  const store = new AppStore();
  store.patch({ role: 'editor' });
  const api = fullFakeApi();
  const app = mountApp(document.getElementById('root')!, api, store, () => createStubRenderer());
  const input = document.getElementById('command-input') as HTMLInputElement;
  return {
    store,
    api,
    app,
    input,
    undo: document.getElementById('undo-button') as HTMLButtonElement,
    redo: document.getElementById('redo-button') as HTMLButtonElement,
  };
}

function pressEnter(input: HTMLInputElement): void {
  input.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true }));
}

describe('M6 full-chain undo/redo (mountApp)', () => {
  vi.restoreAllMocks();

  it('undo/redo behave identically for command-line and menu inputs', async () => {
    const actions: Array<(m: ReturnType<typeof mountFull>) => void> = [
      (m) => { m.input.value = 'circle 5,5 3'; pressEnter(m.input); },
      (m) => { (document.getElementById('stdpart-button') as HTMLButtonElement).click(); },
    ];
    for (const act of actions) {
      const m = mountFull();
      act(m);
      await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(1));
      expect(m.store.state.canUndo).toBe(true);
      m.undo.click();
      await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(0));
      expect(m.store.state.canRedo).toBe(true);
      m.redo.click();
      await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(1));
      expect(m.store.state.canUndo).toBe(true);
      // 文档模型随 undo/redo 同步
      expect(m.store.state.document.formatVersion).toBe(1);
    }
  });

  it('submission locks local undo; confirmation resets the stack and new steps are undoable', async () => {
    const m = mountFull();
    m.store.patch({ sessionId: 's1', token: 't', userId: 'u1', username: 'alice' });
    m.input.value = 'circle 1,1 1';
    pressEnter(m.input);
    await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(1));
    expect(m.store.state.canUndo).toBe(true);

    // 提交待确认变更 → 本地撤销栈冻结，独立待确认层登记（每客户端一层）
    (document.getElementById('submit-change-button') as HTMLButtonElement).click();
    await vi.waitFor(() => expect(m.api.submitChange).toHaveBeenCalled());
    await vi.waitFor(() => expect(m.store.state.undoLocked).toBe(true));
    expect(m.store.state.pendingLayers).toEqual([expect.objectContaining({
      layerId: 'pending-client-web-a',
      authorUserId: 'u1',
      authorClientId: 'client-web-a',
      displayName: 'alice',
    })]);

    // 提交成功后本地几何同步为服务端正式版本（fake 正式版本为空），撤销栈已冻结
    await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(0));
    // 锁定期间撤销被拒绝
    m.undo.click();
    await new Promise((resolve) => setTimeout(resolve, 80));
    expect(m.store.state.geometry.elements).toHaveLength(0);
    expect(m.store.state.canUndo).toBe(false);

    // 主客户端确认 → 清空撤销栈（正式版本不允许单方撤销）
    await vi.waitFor(() => {
      expect(document.querySelector('#pending-list .confirm-button')).not.toBeNull();
    });
    (document.querySelector('#pending-list .confirm-button') as HTMLButtonElement).click();
    await vi.waitFor(() => expect(m.api.confirmChange).toHaveBeenCalled());
    await vi.waitFor(() => expect(m.store.state.undoLocked).toBe(false));
    expect(m.store.state.canUndo).toBe(false);
    expect(m.store.state.pendingLayers).toEqual([]);

    // 之后的新本地步骤可继续推栈撤销
    m.input.value = 'circle 2,2 1';
    pressEnter(m.input);
    await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(1));
    expect(m.store.state.canUndo).toBe(true);
    m.undo.click();
    await vi.waitFor(() => expect(m.store.state.geometry.elements).toHaveLength(0));
  });
});
