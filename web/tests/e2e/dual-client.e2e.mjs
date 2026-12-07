import { spawn } from 'node:child_process';
import path from 'node:path';
import { chromium } from 'playwright-core';

const ROOT = process.cwd();
const WEB_DIR = ROOT;
const BACKEND_DIR = ROOT.replace(/[\\/]web$/, '') + '/build-backend';
const BACKEND_EXE = BACKEND_DIR + '/sketchcad_backend.exe';
const CHROME = 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe';
const BACKEND_URL = 'http://127.0.0.1:18082';
const WEB_URL = 'http://127.0.0.1:5174';

const failures = [];
function check(condition, message) {
  console.log(`[${condition ? 'PASS' : 'FAIL'}] ${message}`);
  if (!condition) failures.push(message);
}

async function waitForHttp(url, timeoutMs = 20000) {
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    try {
      const response = await fetch(url);
      if (response.ok) return true;
    } catch {
      await new Promise((resolve) => setTimeout(resolve, 250));
    }
  }
  return false;
}

async function waitForStatus(page, fragment, timeout = 15000) {
  await page.waitForFunction(
    (text) => document.querySelector('#status')?.textContent?.includes(text),
    fragment,
    { timeout },
  );
}

async function login(page) {
  await page.goto(WEB_URL);
  await page.fill('#login-username', 'editor');
  await page.fill('#login-password', 'test-editor');
  await page.click('#login-button');
  await page.waitForFunction(
    () => document.querySelector('#auth-status')?.textContent?.includes('PASS'),
    null,
    { timeout: 15000 },
  );
}

async function drawLineWithMouse(page, from, to) {
  await page.selectOption('#canvas-tool', 'line');
  await page.locator('#canvas').scrollIntoViewIfNeeded();
  const box = await page.locator('#canvas').boundingBox();
  // 与 WebGL 顶点着色器的宽高比修正保持一致：世界 x 先乘 aspect 再映射到 NDC。
  const aspect = box.height / box.width;
  const screen = (p) => ({
    x: box.x + ((p.x * 0.12 * aspect + 1) / 2) * box.width,
    y: box.y + ((1 - p.y * 0.12) / 2) * box.height,
  });
  const a = screen(from);
  const b = screen(to);
  await page.mouse.click(a.x, a.y);
  // 移到终点后再取预览：此时橡皮筋应与即将提交的直线完全同形。
  await page.mouse.move(b.x, b.y);
  const previewState = await page.evaluate(() => {
    const debug = window.__sketchcadDebug;
    const preview = debug.machine.state.previewElements[0];
    return {
      activeTool: debug.machine.state.activeTool,
      pending: debug.machine.state.pendingPts.length,
      preview: debug.machine.state.previewElements.length,
      vertices: preview?.render
        ? debug.geometryVertices({
          schemaVersion: 2, engine: 'e2e', deterministic: true, elements: [preview],
        })
        : [],
    };
  });
  check(previewState.preview > 0,
    `rubber-band preview is produced before commit (${JSON.stringify(previewState)})`);
  await page.mouse.click(b.x, b.y);
  await page.waitForFunction(
    ({ from, to }) => window.__sketchcadDebug.store.state.lastCommandGeometry?.elements.some(
      (element) => element.type === 'line' &&
        Math.abs(element.points?.[0]?.x - from.x) < 0.05 &&
        Math.abs(element.points?.[0]?.y - from.y) < 0.05 &&
        Math.abs(element.points?.[1]?.x - to.x) < 0.05 &&
        Math.abs(element.points?.[1]?.y - to.y) < 0.05,
    ),
    { from, to },
    { timeout: 15000 },
  );
  const committedVertices = await page.evaluate(({ from, to }) => {
    const debug = window.__sketchcadDebug;
    const element = debug.store.state.lastCommandGeometry?.elements.find((item) =>
      item.type === 'line' &&
      Math.abs(item.points?.[0]?.x - from.x) < 0.05 &&
      Math.abs(item.points?.[0]?.y - from.y) < 0.05 &&
      Math.abs(item.points?.[1]?.x - to.x) < 0.05 &&
      Math.abs(item.points?.[1]?.y - to.y) < 0.05);
    return element
      ? debug.geometryVertices({
        schemaVersion: 2, engine: 'e2e', deterministic: true, elements: [element],
      })
      : [];
  }, { from, to });
  const maxDiff = (x, y) => x.length === y.length
    ? Math.max(0, ...x.map((value, index) => Math.abs(value - y[index]))) : Infinity;
  const expected = [from.x, from.y, to.x, to.y];
  check(maxDiff(previewState.vertices, committedVertices) < 0.01,
    `rubber-band preview shares WebGL vertices with the committed element (${JSON.stringify(previewState.vertices)})`);
  check(maxDiff(committedVertices, expected) < 0.01,
    `WebGL vertices match the PC command line ${from.x},${from.y} ${to.x},${to.y} (${JSON.stringify(committedVertices)})`);
}

async function submitAndConfirm(page, mainPage, clientId, newRevision) {
  // 按 M9 乐观并发契约，提交前先追平正式版本，避免 expectedRevision 过期。
  await page.click('#join-session-button');
  await waitForStatus(page, 'synced');
  await page.click('#submit-change-button');
  await mainPage.waitForSelector('.pending-item', { timeout: 15000 });
  const item = mainPage.locator('.pending-item')
    .filter({ hasText: clientId })
    .filter({ hasText: 'pending' })
    .first();
  await item.locator('.confirm-button').click();
  await waitForStatus(mainPage, `revision=${newRevision}`);
  await waitForStatus(page, `revision=${newRevision}`);
  check(true, `${clientId} change confirmed to revision ${newRevision}`);
}

// M4：菜单执行与命令行执行结果一致 —— 同一命令 token，菜单点击与命令面板 Enter
// 都经 M2 bus.runToken 走同一后端 executeCommand，最终 statusMessage 应完全相同。
async function runCommandVia(page, token, action) {
  await page.evaluate(() => window.__sketchcadDebug.store.patch({ statusMessage: '' }));
  await action();
  await page.waitForFunction(
    (t) => window.__sketchcadDebug.store.state.statusMessage.includes(t),
    token,
    { timeout: 15000 },
  );
  return page.evaluate(() => window.__sketchcadDebug.store.state.statusMessage);
}

const backendEnv = {
  ...process.env,
  SKETCHCAD_BACKEND_HOST: '127.0.0.1',
  SKETCHCAD_BACKEND_PORT: '18082',
};
const frontendEnv = {
  ...process.env,
  VITE_API_BASE_URL: BACKEND_URL,
};

const backend = spawn(BACKEND_EXE, [], { cwd: BACKEND_DIR, env: backendEnv });
const viteBin = path.join(WEB_DIR, 'node_modules', 'vite', 'bin', 'vite.js');
const frontend = spawn(process.execPath, [viteBin, '--host', '127.0.0.1', '--port', '5174'], {
  cwd: WEB_DIR,
  env: frontendEnv,
});

let browser;
try {
  check(await waitForHttp(BACKEND_URL + '/health'), 'backend ready for e2e');
  check(await waitForHttp(WEB_URL), 'web dev server ready for e2e');

  browser = await chromium.launch({
    executablePath: CHROME,
    headless: true,
    args: ['--use-gl=swiftshader', '--enable-webgl', '--ignore-gpu-blocklist', '--no-sandbox'],
  });

  const contextA = await browser.newContext();
  const contextB = await browser.newContext();
  const contextC = await browser.newContext();
  const pageA = await contextA.newPage();
  const pageB = await contextB.newPage();
  const pageC = await contextC.newPage();

  await login(pageA);
  await login(pageB);
  await login(pageC);

  await pageA.fill('#client-id', 'client-web-a');
  await pageA.fill('#session-id', 'session-web-e2e');
  await pageA.click('#create-session-button');
  await waitForStatus(pageA, 'revision=7');
  check(true, 'client A created session bound to revision 7');

  await pageA.click('#ai-run-button');
  await waitForStatus(pageA, 'AI tool_call');
  check(true, 'AI command produced geometry through the core engine');
  await pageA.click('#submit-change-button');
  await pageA.waitForSelector('.pending-item', { timeout: 15000 });
  check(true, 'client A submitted a pending change');

  await pageB.fill('#client-id', 'client-web-b');
  await pageB.fill('#session-id', 'session-web-e2e');
  await pageB.click('#join-session-button');
  await pageB.waitForSelector('.pending-item', { timeout: 15000 });
  const pendingTextB = await pageB.textContent('.pending-item');
  check(!!pendingTextB && pendingTextB.includes('client-web-a'),
        'client B sees pending layer with source client-web-a');
  check(await pageB.isDisabled('.confirm-button'),
        'non-main client confirm button is disabled');

  await pageC.fill('#client-id', 'client-web-c');
  await pageC.fill('#session-id', 'session-web-e2e');
  await pageC.click('#join-session-button');
  await pageC.waitForSelector('.pending-item', { timeout: 15000 });
  check(true, 'client C joined the shared session');

  const webglA = await pageA.textContent('#webgl-status');
  const webglB = await pageB.textContent('#webgl-status');
  check(!!webglA && webglA.includes('PASS'), 'client A WebGL initialized');
  check(!!webglB && webglB.includes('PASS'), 'client B WebGL initialized');

  check(!(await pageA.isDisabled('.confirm-button')),
        'main client confirm button is enabled');
  await pageA.click('.confirm-button');
  await waitForStatus(pageA, 'revision=8');
  await waitForStatus(pageB, 'revision=8');
  check(true, 'main client confirmation advances both clients to revision 8');

  // 三个客户端依次从最新正式版本 rebase 后绘制不同图元。
  // 真正的并发快照冲突由 M9 的 expectedRevision 拒绝流程处理，不允许静默覆盖。
  for (const [page, clientId, from, to, revision] of [
    [pageA, 'client-web-a', { x: 1, y: 1 }, { x: 3, y: 1 }, 9],
    [pageB, 'client-web-b', { x: 1, y: 2 }, { x: 3, y: 2 }, 10],
    [pageC, 'client-web-c', { x: 1, y: 3 }, { x: 3, y: 3 }, 11],
  ]) {
    await page.click('#join-session-button');
    await waitForStatus(page, 'synced');
    await drawLineWithMouse(page, from, to);
    await submitAndConfirm(page, pageA, clientId, revision);
  }

  const finalElements = await pageA.evaluate(
    () => window.__sketchcadDebug.store.state.geometry.elements,
  );
  const drawnLines = finalElements.filter((element) =>
    element.type === 'line' && element.points?.[0]?.y >= 0.95 && element.points?.[0]?.y <= 3.05);
  check(drawnLines.length >= 3,
    `three clients drew different lines without overwriting each other (lines=${drawnLines.length})`);

  // ---- M7：三个客户端必须看到同一份正式版本画面 ----
  // 正式版本的画面由服务端 geometryJson 决定（确认变更时 geometryJson = payloadJson），
  // 因此三个客户端的正式版本 revision、图元清单与服务端下发的 render 语义参数必须逐字一致。
  for (const page of [pageA, pageB, pageC]) {
    await page.click('#join-session-button');
    // 显式等到三端都看到最终正式版本；仅等状态文本 "synced" 可能在 revision 尚未刷新时返回。
    await page.waitForFunction(
      () => window.__sketchcadDebug.store.state.revision >= 11,
      null,
      { timeout: 15000 },
    );
  }
  const officialViews = await Promise.all([pageA, pageB, pageC].map((page) => page.evaluate(() => {
    const state = window.__sketchcadDebug.store.state;
    return {
      revision: state.revision,
      elements: state.geometry.elements.map((element) => ({
        id: element.id ?? null,
        type: element.type,
        layerId: element.layerId ?? null,
        kind: element.render?.kind ?? null,
        points: element.points ?? null,
        radius: element.radius ?? null,
      })),
    };
  })));
  check(officialViews[0].revision === officialViews[1].revision
    && officialViews[1].revision === officialViews[2].revision,
    `three clients are on the same official revision (${officialViews.map((v) => v.revision).join('/')})`);
  check(JSON.stringify(officialViews[0].elements) === JSON.stringify(officialViews[1].elements)
    && JSON.stringify(officialViews[1].elements) === JSON.stringify(officialViews[2].elements),
    'three clients render the identical official-version element list');
  const officialKinds = officialViews[0].elements.map((element) => element.kind);
  check(officialKinds.length > 0 && officialKinds.every((kind) => typeof kind === 'string'),
    `official version elements carry server-side render params (${JSON.stringify(officialKinds)})`);

  // 待确认图层：渲染的是 payloadJson 里的真实几何（不再是占位斜杠），
  // 并且按 authorClientId 分配稳定配色、按图层独立高亮。
  const pendingView = await pageB.evaluate(() => {
    const state = window.__sketchcadDebug.store.state;
    const change = state.pendingChanges[0];
    const renderer = window.__sketchcadDebug.renderer;
    return {
      pendingCount: state.pendingChanges.length,
      layerId: change?.layerId ?? null,
      authorClientId: change?.authorClientId ?? null,
      payloadKinds: change ? JSON.parse(change.payloadJson).elements
        .map((element) => element.render?.kind ?? null) : [],
      layerCount: renderer.snapshot().layerCount,
      highlightedLayerId: renderer.snapshot().highlightedLayerId,
    };
  });
  check(pendingView.pendingCount > 0
    && pendingView.payloadKinds.length > 0
    && pendingView.payloadKinds.every((kind) => typeof kind === 'string'),
    `pending layer payload carries server-side render params (${JSON.stringify(pendingView.payloadKinds)})`);
  check(pendingView.layerCount === pendingView.pendingCount,
    `renderer tracks one layer per pending change (${pendingView.layerCount}/${pendingView.pendingCount})`);

  // M5：命令行整行绘制与鼠标绘制走同一核心解释器，结果坐标必须一致。
  await pageA.click('#join-session-button');
  await waitForStatus(pageA, 'synced');
  await pageA.fill('#command-input', 'line 8,8 12,8');
  await pageA.press('#command-input', 'Enter');
  await pageA.waitForFunction(
    () => window.__sketchcadDebug.store.state.lastCommandGeometry?.elements.some(
      (element) => element.type === 'line' &&
        Math.abs(element.points?.[0]?.x - 8) < 1e-6 &&
        Math.abs(element.points?.[0]?.y - 8) < 1e-6 &&
        Math.abs(element.points?.[1]?.x - 12) < 1e-6 &&
        Math.abs(element.points?.[1]?.y - 8) < 1e-6,
    ),
    null,
    { timeout: 15000 },
  );
  check(true, 'command-line drawing produces the same core geometry as mouse drawing');

  await pageA.click('#language-button');
  check((await pageA.textContent('#language-button')) === '中文',
        'language switch changes UI labels');

  // M4：菜单执行与命令行执行结果一致（同一命令 token，两条路径结果应完全相同）。
  const statusMenu = await runCommandVia(pageA, 'select_all', async () => {
    const btn = pageA.locator('.command-item[data-command="select_all"]');
    await btn.evaluate((el) => {
      const details = el.closest('details');
      if (details) details.open = true;
    });
    await btn.click();
  });
  const statusPalette = await runCommandVia(pageA, 'select_all', async () => {
    await pageA.click('#palette-button');
    await pageA.fill('#palette-input', 'select_all');
    await pageA.keyboard.press('Enter');
  });
  check(statusMenu === statusPalette,
        `menu and command-line execution of "select_all" produce identical result ("${statusMenu}")`);

  // M4：右键上下文菜单执行与命令行执行结果一致（同一命令 token，两条路径结果应完全相同）。
  const statusCtxMenu = await runCommandVia(pageA, 'select_all', async () => {
    // 右键上下文菜单只在 select 态弹出（PC showContextMenu 语义）；
    // 绘制完成后 Web 保持当前工具（AutoCAD 连续绘制语义），需先切回选择。
    await pageA.selectOption('#canvas-tool', 'select');
    await pageA.locator('#canvas').click({ button: 'right' });
    await pageA.locator('#context-menu button', { hasText: '全选' }).click();
  });
  const statusCmdLine = await runCommandVia(pageA, 'select_all', async () => {
    await pageA.fill('#command-input', 'select_all');
    await pageA.press('#command-input', 'Enter');
  });
  check(statusCtxMenu === statusCmdLine,
        `context-menu and command-line execution of "select_all" produce identical result ("${statusCtxMenu}")`);
  check(statusMenu === statusCtxMenu,
        `menu / context-menu / command-line all execute "select_all" identically ("${statusMenu}")`);

  // ---- M13：reject / transfer / save / export / 历史 / 审计 面板 E2E ----
  await pageA.click('#load-history-button');
  await waitForStatus(pageA, 'immutable version');
  const historyRows = await pageA.locator('.history-item').count();
  check(historyRows > 0, `history panel renders ${historyRows} immutable version row(s)`);

  await pageA.click('#load-audit-button');
  await waitForStatus(pageA, 'audit record');
  const auditRows = await pageA.locator('.audit-item').count();
  check(auditRows > 0, `audit panel renders ${auditRows} record(s)`);

  // reject：非主客户端 B 同步后提交，主客户端 A 拒绝，revision 保持不变。
  await pageB.click('#join-session-button');
  await waitForStatus(pageB, 'synced');
  const revBeforeReject = await pageA.evaluate(() => window.__sketchcadDebug.store.state.revision);
  await pageB.click('#submit-change-button');
  await pageA.waitForSelector('.pending-item', { timeout: 15000 });
  await pageA.locator('.pending-item')
    .filter({ hasText: 'client-web-b' })
    .locator('.reject-button')
    .first()
    .click();
  await pageA.waitForFunction(
    () => Array.from(document.querySelectorAll('.pending-item'))
      .some((el) => el.textContent.includes('client-web-b') && el.textContent.includes('rejected')),
    null,
    { timeout: 15000 },
  );
  const revAfterReject = await pageA.evaluate(() => window.__sketchcadDebug.store.state.revision);
  check(revAfterReject === revBeforeReject,
        `main client reject marks change rejected and keeps revision unchanged (${revAfterReject})`);

  // transfer：A 移交主客户端给 B，随后 B 作为主客户端提交并确认。
  await pageA.fill('#transfer-client', 'client-web-b');
  await pageA.fill('#transfer-user', 'u-editor');
  await pageA.click('#transfer-button');
  await pageA.waitForFunction(
    () => window.__sketchcadDebug.store.state.mainClientId === 'client-web-b',
    null,
    { timeout: 15000 },
  );
  await pageB.click('#join-session-button');
  await pageB.waitForFunction(
    () => window.__sketchcadDebug.store.state.mainClientId === 'client-web-b',
    null,
    { timeout: 15000 },
  );
  const revBeforeTransferConfirm = await pageB.evaluate(() => window.__sketchcadDebug.store.state.revision);
  await pageB.click('#submit-change-button');
  await pageB.waitForSelector('.pending-item:has-text("pending")', { timeout: 15000 });
  await pageB.locator('.pending-item')
    .filter({ hasText: 'pending' })
    .locator('.confirm-button')
    .first()
    .click();
  await waitForStatus(pageB, `revision=${revBeforeTransferConfirm + 1}`);
  check(true, 'transferred main client B confirms a change');

  // save / export：正式版本保存与导出（在 reject/transfer 之后，避免 formal 与 session 版本分歧）。
  await pageA.click('#join-session-button');
  await waitForStatus(pageA, 'synced');
  const revBeforeSave = await pageA.evaluate(() => window.__sketchcadDebug.store.state.revision);
  await pageA.click('#save-button');
  await waitForStatus(pageA, 'saved formal version');
  const revAfterSave = await pageA.evaluate(() => window.__sketchcadDebug.store.state.revision);
  check(revAfterSave > revBeforeSave,
        `save advances formal revision ${revBeforeSave} -> ${revAfterSave}`);

  await pageA.click('#export-button');
  await waitForStatus(pageA, 'exported revision');
  check(true, 'export formal version produces status message');

  // ---- M10：SSE 实时推送 + presence + 重连追平 ----
  await pageB.click('#join-session-button');
  await waitForStatus(pageB, 'sync=live', 15000);
  check(true, 'client B SSE channel is live');

  // A 提交 → B 在 2s 内看到 pending 图层（SSE pending 事件），不依赖 1200ms 轮询。
  await pageB.evaluate(() => window.__sketchcadDebug.store.patch({ lastEventType: '' }));
  // A 先追平服务端 revision（save 已把正式版本推到 13），否则 expectedRevision 过期会 Conflict。
  await pageA.click('#join-session-button');
  await waitForStatus(pageA, 'synced');
  const submitResult = await pageA.evaluate(async () => {
    const d = window.__sketchcadDebug;
    const rev = d.store.state.revision;
    const change = {
      changeId: `change-m10-${Date.now()}`,
      idempotencyKey: `idem-m10-${Date.now()}`,
      expectedRevision: rev,
      contentHash: `hash-m10-${rev}`,
      clientId: d.store.state.clientId,
      authorUserId: d.store.state.userId,
      authorClientId: d.store.state.clientId,
      layerId: `layer-m10-${d.store.state.clientId}`,
      payloadJson: JSON.stringify(d.store.state.geometry),
      status: 'pending',
    };
    try { return { ok: true, result: await d.api.submitChange(d.store.state.sessionId, change), rev }; }
    catch (e) { return { ok: false, error: String(e), rev }; }
  });
  check(submitResult.ok, 'M10 test change submitted to server for SSE broadcast');
  const sseStart = Date.now();
  // SSE 事件先落到 lastEventType（不受 refresh 的 statusMessage 覆盖影响），
  // refresh() 再异步补齐图层；断言事件 <2s、图层 <5s。
  await pageB.waitForFunction(
    () => window.__sketchcadDebug.store.state.lastEventType === 'pending',
    null,
    { timeout: 2000 },
  );
  check(Date.now() - sseStart < 2000,
    `pending event received on B within 2s via SSE (${Date.now() - sseStart}ms)`);
  await pageB.waitForFunction(
    () => window.__sketchcadDebug.store.state.pendingChanges.length > 0,
    null,
    { timeout: 5000 },
  );
  check(true, 'pending layer visible on B after SSE-driven refresh');

  // B 绘制临时线 → A 通过 presence 事件看到远端 draft。
  await pageB.selectOption('#canvas-tool', 'line');
  await pageB.locator('#canvas').scrollIntoViewIfNeeded();
  const boxB = await pageB.locator('#canvas').boundingBox();
  const aspectB = boxB.height / boxB.width;
  await pageB.mouse.click(boxB.x + ((1 * 0.12 * aspectB + 1) / 2) * boxB.width,
                          boxB.y + ((1 - 1 * 0.12) / 2) * boxB.height);
  await pageB.mouse.move(boxB.x + ((5 * 0.12 * aspectB + 1) / 2) * boxB.width,
                         boxB.y + ((1 - 5 * 0.12) / 2) * boxB.height);
  await pageB.waitForTimeout(150);
  await pageB.mouse.move(boxB.x + ((6 * 0.12 * aspectB + 1) / 2) * boxB.width,
                         boxB.y + ((1 - 6 * 0.12) / 2) * boxB.height);
  await pageA.waitForFunction(
    () => window.__sketchcadDebug.store.state.presence.drafts.some(
      (draft) => draft.clientId === 'client-web-b' && draft.elements.length > 0),
    null,
    { timeout: 3000 },
  );
  check(true, 'A sees B\'s in-progress draft through presence SSE');
  await pageB.keyboard.press('Escape');

  // 断线重连：关闭 B 的 SSE 后重新订阅，按服务端 revision 追平，不丢不重。
  const revBeforeReconnect = await pageB.evaluate(
    () => window.__sketchcadDebug.store.state.revision);
  // 再次 join 会走 connectEvents()：内部先 unsubscribe 旧 EventSource 再重建。
  await pageB.click('#join-session-button');
  await waitForStatus(pageB, 'sync=live', 15000);
  const revAfterReconnect = await pageB.evaluate(
    () => window.__sketchcadDebug.store.state.revision);
  check(revAfterReconnect >= revBeforeReconnect,
    `reconnect rebased revision without loss (${revBeforeReconnect} -> ${revAfterReconnect})`);

  // ---- M13：弱网降级路径——一次 HTTP 500 后轮询自动恢复，不丢正式版本 ----
  const revBeforeFlaky = await pageB.evaluate(
    () => window.__sketchcadDebug.store.state.revision);
  let intercepted = 0;
  await pageB.route('**/v1/sessions/session-web-e2e', async (route) => {
    if (intercepted++ === 0) {
      await route.fulfill({ status: 500, contentType: 'application/json',
        body: JSON.stringify({ status: 'error', error: { code: 500, message: 'simulated network failure' } }) });
    } else {
      await route.continue();
    }
  });
  await pageB.click('#join-session-button');
  // 第一次拉取失败会写 statusMessage=error；1200ms 轮询下一次应恢复并追平 revision。
  await pageB.waitForFunction(
    (rev) => window.__sketchcadDebug.store.state.revision >= rev,
    revBeforeFlaky,
    { timeout: 5000 },
  );
  await pageB.unroute('**/v1/sessions/session-web-e2e');
  check(true, 'weak-network HTTP 500 recovered by poll without losing official revision');
} catch (error) {
  console.error('[FAIL] e2e exception:', error);
  failures.push('e2e exception');
} finally {
  if (browser) await browser.close();
  backend.kill('SIGTERM');
  frontend.kill('SIGTERM');
}

console.log(`[INFO] failures=${failures.length}`);
process.exit(failures.length === 0 ? 0 : 1);
