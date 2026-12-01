import type { ApiClient } from './api';
import { CommandHistory, completePrefix, DRAW_OPTIONS, formatOptionPrompt, matchOption } from './commandLine';
import { asGeometry, createCommandBus, type CommandSource } from './commands';
import { conflictFromError, isConflictError } from './conflict';
import { InteractionMachine, type InteractionContext, type Point } from './interaction';
import {
  commandEntries,
  commandsByCategory,
  evaluateFeature,
  featureCommand,
  featureEntries,
  featuresByGroup,
  filterCommands,
  type MenuModel,
} from './menu';
import { translate } from './i18n';
import { canUse } from './permissions';
import {
  AppStore,
  type AppState,
  type GeometryElement,
  type PendingChange,
  type PresenceState,
} from './state';
import { POLL_INTERVAL_MS } from './config';
import type { WebGLRenderer } from './webgl';

function element<T extends HTMLElement>(id: string): T {
  const found = document.getElementById(id);
  if (!found) {
    throw new Error(`missing element #${id}`);
  }
  return found as T;
}

export function mountApp(
  root: HTMLElement,
  api: ApiClient,
  store: AppStore,
  createRenderer: (canvas: HTMLCanvasElement) => WebGLRenderer,
): { renderer: WebGLRenderer; machine: InteractionMachine; bus: ReturnType<typeof createCommandBus> } {
  const bus = createCommandBus(api, store);
  const machine = new InteractionMachine();
  let lastActionAt = 0;
  // 统一动作打点：refresh() 只在 2 秒后才覆盖状态提示（POLL_INTERVAL_MS=1200ms），
  // 所有用户动作都必须打点，否则命令/按钮反馈会在下一次轮询被立刻抹掉（表现为"点了没反应"）。
  const markAction = (): void => { lastActionAt = Date.now(); };
  root.innerHTML = `
    <header class="topbar">
      <div class="topbar-brand">
        <img src="/SketchCAD.png" alt="SketchCAD" class="brand-logo" />
        <h1>SketchCAD Web MVP</h1>
      </div>
      <div class="topbar-actions">
        <button id="language-button" data-i18n="language">English</button>
        <button id="palette-button" title="Ctrl+Shift+P">命令面板</button>
        <button id="login-open-button" data-i18n="login">登录</button>
      </div>
    </header>
    <nav id="menubar" class="menubar"></nav>
    <div id="command-palette" class="palette" hidden>
      <input id="palette-input" placeholder="输入命令名 / 中文名过滤（↑↓ 选择，Enter 执行，Esc 关闭）" />
      <ul id="palette-list"></ul>
    </div>
    <main class="layout">
      <aside class="sidebar">
        <section class="panel">
          <h2 data-i18n="workspace">工作台</h2>
          <label><span data-i18n="clientId">客户端 ID</span><input id="client-id" value="client-web-a" /></label>
          <div class="row">
            <input id="session-id" placeholder="session-web-1" />
            <button id="create-session-button" data-i18n="createSession">创建会话</button>
            <button id="join-session-button" data-i18n="join">加入会话</button>
          </div>
        </section>

        <section class="panel">
          <h2 data-i18n="command">命令</h2>
          <div class="row">
            <input id="command-input" value="line 0,0 10,0"
              placeholder="输入命令 (如 line 0,0 10,0) — 输入 help 查看, Tab 补全, ↑↓ 历史" />
            <button id="execute-command-button" data-i18n="execute">执行</button>
          </div>
          <p id="command-hint" class="status"></p>
          <div id="confirmation-panel" hidden>
            <span id="confirmation-message"></span>
            <button id="confirm-danger-button">确认执行</button>
          </div>
          <h2 data-i18n="ai">AI 辅助</h2>
          <div class="row">
            <input id="ai-prompt" value="use tool to draw stdpart" />
            <button id="ai-run-button" data-i18n="runAi">生成并绘图</button>
          </div>
          <h2 data-i18n="stdpart">标准件</h2>
          <div class="row">
            <input id="stdpart-type" value="T形槽用螺栓" />
            <input id="stdpart-spec" value="M10X100" />
            <button id="stdpart-button" data-i18n="generate">生成标准件</button>
          </div>
          <div class="row">
            <button id="submit-change-button" data-i18n="submitPending">提交待确认变更</button>
            <button id="save-button" data-i18n="save">保存正式版本</button>
            <button id="export-button" data-i18n="export">导出正式版本</button>
          </div>
          <div id="conflict-panel" hidden>
            <p id="conflict-message" class="status"></p>
            <button id="reload-conflict-button">重新加载版本并重试</button>
          </div>
        </section>

        <section class="panel">
          <h2 data-i18n="pending">待确认图层</h2>
          <div id="role-status" class="status"></div>
          <div id="pending-list"></div>
          <h3 data-i18n="transfer">移交主客户端</h3>
          <div class="row">
            <input id="transfer-client" placeholder="client-web-b" />
            <input id="transfer-user" placeholder="u-editor" />
            <button id="transfer-button" data-i18n="transfer">移交主客户端</button>
          </div>
        </section>

        <section class="panel" id="history-panel">
          <h2 data-i18n="history">历史版本</h2>
          <p class="status" data-i18n="readOnly"></p>
          <button id="load-history-button" data-i18n="loadHistory">加载历史版本</button>
          <div id="history-list"></div>
          <p id="version-diff" class="status"></p>
        </section>

        <section class="panel" id="audit-panel">
          <h2 data-i18n="audit">图层审计</h2>
          <div class="row">
            <input id="audit-action" placeholder="action (e.g. 2)" />
            <input id="audit-actor" placeholder="u-editor" />
            <input id="audit-target" placeholder="change id" />
            <button id="load-audit-button" data-i18n="loadAudit">加载审计</button>
          </div>
          <div id="audit-list"></div>
        </section>
      </aside>

      <section class="canvas-area">
        <div class="canvas-toolbar">
          <label class="tool-label"><span>画布工具</span>
            <select id="canvas-tool">
              <option value="select">选择</option>
              <option value="line">直线</option>
              <option value="circle">圆</option>
              <option value="arc">圆弧</option>
              <option value="rect">矩形</option>
            </select>
          </label>
          <button id="ortho-button">正交 F8</button>
          <button id="grid-button">栅格 F9</button>
          <button id="polar-button">极轴 P</button>
          <button id="osnap-button">对象捕捉</button>
          <button id="clear-button" title="清空画布（clear 命令，危险操作需二次确认）">清空画布</button>
          <span id="tool-prompt" class="status"></span>
        </div>
        <div class="canvas-host">
          <canvas id="canvas" width="800" height="480"></canvas>
        </div>
        <div class="canvas-status">
          <p id="webgl-status" class="status"></p>
          <p id="status" class="status"></p>
        </div>
      </section>
    </main>

    <div id="login-modal" class="modal">
      <div class="modal-dialog">
        <div class="modal-header">
          <img src="/SketchCAD.png" alt="SketchCAD" class="modal-logo" />
          <h2 data-i18n="login">登录</h2>
          <button id="login-close" class="modal-close" aria-label="关闭">&times;</button>
        </div>
        <div class="modal-body">
          <label><span data-i18n="username">用户名</span><input id="login-username" value="editor" /></label>
          <label><span data-i18n="password">密码</span><input id="login-password" type="password" value="test-editor" /></label>
          <p id="auth-status" class="status"></p>
        </div>
        <div class="modal-footer">
          <button id="login-button" data-i18n="login">登录</button>
        </div>
      </div>
    </div>
  `;

  let localGeometryDirty = false;
 const canvas = element<HTMLCanvasElement>('canvas');
  const renderer = createRenderer(canvas);
  const rendererReady = renderer.init();
  store.patch({
    webglStatus: rendererReady ? 'PASS' : 'SKIPPED: WebGL unavailable',
  });

  const applyI18n = (): void => {
    document.querySelectorAll<HTMLElement>('[data-i18n]').forEach((node) => {
      node.textContent = translate(store.state.language, node.dataset.i18n ?? '');
    });
  };

  const renderPending = (): void => {
    const list = element<HTMLDivElement>('pending-list');
    list.innerHTML = '';
    if (store.state.pendingChanges.length === 0) {
      const empty = document.createElement('p');
      empty.textContent = translate(store.state.language, 'noPending');
      list.appendChild(empty);
      return;
    }
    for (const change of store.state.pendingChanges) {
      const item = document.createElement('div');
      item.className = 'pending-item';
      item.dataset.changeId = change.changeId;
      item.textContent = `${change.layerId} · ${change.authorClientId} · ${change.status}`;
      const confirm = document.createElement('button');
      confirm.className = 'confirm-button';
      confirm.textContent = translate(store.state.language, 'confirm');
      confirm.disabled = !canUse(store.permissionContext(), 'confirm');
      confirm.addEventListener('click', () => void confirmChange(change));
      const reject = document.createElement('button');
      reject.className = 'reject-button';
      reject.textContent = translate(store.state.language, 'reject');
      reject.disabled = !canUse(store.permissionContext(), 'reject');
      reject.addEventListener('click', () => void rejectChange(change));
      item.appendChild(confirm);
      item.appendChild(reject);
      item.addEventListener('mouseenter', () => renderer.highlightLayer(change.layerId));
      item.addEventListener('mouseleave', () => renderer.highlightLayer(null));
      list.appendChild(item);
    }
  };

  const renderHistory = (): void => {
    const list = element<HTMLDivElement>('history-list');
    list.innerHTML = '';
    for (const version of store.state.versions) {
      const row = document.createElement('div');
      row.className = 'history-item';
      row.dataset.revision = String(version.revision);
      row.textContent = `r${version.revision} · ${version.contentHash} · ${version.createdBy} · immutable`;
      const view = document.createElement('button');
      view.className = 'view-version-button';
      view.textContent = translate(store.state.language, 'diff');
      view.addEventListener('click', () => void showDiff(version.revision));
      row.appendChild(view);
      list.appendChild(row);
    }
    element<HTMLParagraphElement>('version-diff').textContent = store.state.versionDiff
      ? `r${store.state.versionDiff.fromRevision} → r${store.state.versionDiff.toRevision} · ` +
        `identical=${store.state.versionDiff.identical}`
      : '';
  };

  const renderAudit = (): void => {
    const list = element<HTMLDivElement>('audit-list');
    list.innerHTML = '';
    for (const record of store.state.auditRecords) {
      const row = document.createElement('div');
      row.className = 'audit-item';
      row.dataset.auditId = record.auditId;
      row.textContent = `${record.timestamp} · action=${record.action} · ` +
        `${record.actorUserId}/${record.actorClientId} · ${record.targetId} · ${record.detail}`;
      list.appendChild(row);
    }
  };

  // ---- M4：菜单栏/命令面板（数据源 = PC 单一数据源同步产物）----
  const currentMenuModel = (): MenuModel => ({
    elements: store.state.geometry.elements,
    selection: machine.state.selectedIds,
  });

  // 绘图类命令 → 画布工具映射：菜单点击后切换到对应交互工具，而非发送无参数 token。
  const TOOL_COMMANDS: Record<string, string> = {
    line: 'line',
    circle: 'circle',
    arc: 'arc',
    rect: 'rect',
  };

  const activateTool = (tool: string): void => {
    machine.onActivate(tool);
    lastInputPoint = null; // 新工具重置相对坐标基准点（PC setLastInputPointWorld 语义）
    element<HTMLSelectElement>('canvas-tool').value = tool;
  };

  // ---- 菜单下拉交互：单开手风琴 + 点击外部/选中项/Esc 自动关闭 ----
  // 根因①（展开覆盖界面）：原生 <details> 允许多个下拉同时展开，且绝对定位浮层互相堆叠，
  //   多个菜单一起弹出时会遮挡画布与侧栏。
  // 根因②（点击无响应）：原生 <details> 在选中菜单项后不会自动收起，动作反馈（切换工具/
  //   状态提示）被展开的下拉遮挡，用户感知为"点了没反应"。
  // 修复：用 JS 统一管理 open 状态——同时只允许一个菜单展开；点击菜单项、点击菜单外、
  //   按 Esc 都立即收起下拉；下拉保持有界浮层（max-height + 滚动），不再覆盖整个主界面。
  const allMenus = (): HTMLDetailsElement[] =>
    Array.from(document.querySelectorAll<HTMLDetailsElement>('#menubar details.menu'));

  const closeAllMenus = (): void => {
    allMenus().forEach((menu) => { menu.open = false; });
  };

  const closeOtherMenus = (except: HTMLDetailsElement): void => {
    allMenus().forEach((menu) => { if (menu !== except) menu.open = false; });
  };

  // 菜单项动作统一收口：执行动作后立即收起下拉，让点击反馈立即可见。
  const runMenuItem = (action: () => void): void => {
    action();
    closeAllMenus();
  };

  // 菜单栏只在挂载时构建一次；状态更新走 updateMenubar，避免每次 store.patch 重建 DOM。
  const buildMenubar = (): void => {
    const menubar = element<HTMLElement>('menubar');
    const canExecute = canUse(store.permissionContext(), 'execute');
    menubar.innerHTML = '';
    const makeMenu = (label: string): HTMLDetailsElement => {
      const details = document.createElement('details');
      details.className = 'menu';
      const summary = document.createElement('summary');
      summary.textContent = label;
      details.appendChild(summary);
      // 手风琴：手动控制 open（preventDefault 阻止原生 toggle），
      // 展开当前菜单前先收起其余，保证同时只有一个下拉打开、不互相遮挡。
      summary.addEventListener('click', (event) => {
        event.preventDefault();
        const willOpen = !details.open;
        if (willOpen) closeOtherMenus(details);
        details.open = willOpen;
      });
      return details;
    };
    // 功能菜单：FeatureMenu 目录（group 分组），准入 = PC evaluateFeature ∧ 会话权限。
    for (const [group, items] of featuresByGroup()) {
      const details = makeMenu(group);
      const menuItems = document.createElement('div');
      menuItems.className = 'menu-items';
      for (const item of items) {
        const availability = evaluateFeature(currentMenuModel(), item.id);
        const button = document.createElement('button');
        button.className = 'menu-item';
        button.textContent = item.title;
        button.dataset.feature = item.id;
        button.dataset.tip = item.tip;
        button.disabled = !availability.enabled || !canExecute;
        button.title = availability.enabled ? item.tip : `${item.tip} — ${availability.reason}`;
        button.addEventListener('click', () => runMenuItem(() => {
          const command = featureCommand(item.id);
          if (command) {
            void runMenuCommand(command);
          } else {
            markAction();
            store.patch({ statusMessage: `功能「${item.title}」的 Web 端命令尚未实现` });
          }
        }));
        menuItems.appendChild(button);
      }
      details.appendChild(menuItems);
      menubar.appendChild(details);
    }
    // 命令菜单：command_catalog.json（category 分组），绘图命令切工具，其余走命令总线。
    for (const [category, items] of commandsByCategory()) {
      const details = makeMenu(category);
      const menuItems = document.createElement('div');
      menuItems.className = 'menu-items';
      for (const item of items) {
        const button = document.createElement('button');
        button.className = 'menu-item command-item';
        button.textContent = item.zhName || item.name;
        button.dataset.command = item.name;
        button.disabled = !canExecute;
        button.title = item.summary || item.name;
        button.addEventListener('click', () => runMenuItem(() => {
          const tool = TOOL_COMMANDS[item.name];
          if (tool) {
            markAction();
            activateTool(tool);
            store.patch({ statusMessage: `已切换到工具：${item.zhName || item.name}` });
          } else {
            // 修复非绘图菜单无响应：统一走命令总线，需要参数的命令回填命令行提示。
            void runMenuCommand(item.name);
          }
        }));
        menuItems.appendChild(button);
      }
      details.appendChild(menuItems);
      menubar.appendChild(details);
    }
  };

  const updateMenubar = (): void => {
    const model = currentMenuModel();
    const canExecute = canUse(store.permissionContext(), 'execute');
    document.querySelectorAll<HTMLButtonElement>('[data-feature]').forEach((button) => {
      const id = button.dataset.feature ?? '';
      const availability = evaluateFeature(model, id);
      button.disabled = !availability.enabled || !canExecute;
      const tip = button.dataset.tip ?? '';
      button.title = availability.enabled ? tip : `${tip} — ${availability.reason}`;
    });
    document.querySelectorAll<HTMLButtonElement>('.command-item').forEach((button) => {
      button.disabled = !canExecute;
    });
  };

  let paletteSelected = 0;
  const executePaletteCommand = (name: string): void => {
    element<HTMLDivElement>('command-palette').hidden = true;
    void runToken(name, 'command-line');
  };

  const renderPalette = (): void => {
    const list = element<HTMLUListElement>('palette-list');
    const hits = filterCommands(element<HTMLInputElement>('palette-input').value).slice(0, 50);
    list.innerHTML = '';
    hits.forEach((entry, index) => {
      const li = document.createElement('li');
      li.textContent = `${entry.zhName || entry.name}  [${entry.name}]`;
      li.dataset.command = entry.name;
      li.dataset.index = String(index);
      li.addEventListener('click', () => executePaletteCommand(entry.name));
      list.appendChild(li);
    });
    paletteSelected = hits.length > 0 ? 0 : -1;
    highlightPalette();
  };

  const highlightPalette = (): void => {
    const list = element<HTMLUListElement>('palette-list');
    Array.from(list.children).forEach((child, index) => {
      child.classList.toggle('selected', index === paletteSelected);
    });
  };

  const openPalette = (): void => {
    element<HTMLDivElement>('command-palette').hidden = false;
    const input = element<HTMLInputElement>('palette-input');
    input.value = '';
    renderPalette();
    input.focus();
  };

  const render = (): void => {
    applyI18n();
    updateMenubar();
    element<HTMLInputElement>('client-id').value = store.state.clientId;
    element<HTMLInputElement>('session-id').value = store.state.sessionId;
    element<HTMLParagraphElement>('status').textContent =
      `revision=${store.state.revision} · ${store.state.statusMessage}`;
    element<HTMLParagraphElement>('webgl-status').textContent =
      `WebGL: ${store.state.webglStatus}`;
    const context = store.permissionContext();
    element<HTMLDivElement>('role-status').textContent =
      `role=${store.state.effectiveRole} · ` +
      (context.isMainClient
        ? translate(store.state.language, 'mainClient')
        : translate(store.state.language, 'nonMainClient'));
    element<HTMLButtonElement>('transfer-button').disabled = !canUse(context, 'transfer');
    element<HTMLButtonElement>('execute-command-button').disabled = !canUse(context, 'execute');
    element<HTMLButtonElement>('ai-run-button').disabled = !canUse(context, 'execute');
    element<HTMLButtonElement>('stdpart-button').disabled = !canUse(context, 'execute');
    element<HTMLButtonElement>('submit-change-button').disabled = !canUse(context, 'submit');
    element<HTMLButtonElement>('save-button').disabled = !canUse(context, 'save');
    element<HTMLButtonElement>('export-button').disabled = !canUse(context, 'export');
    const pendingConfirm = store.state.pendingConfirmation;
    element<HTMLDivElement>('confirmation-panel').hidden = !pendingConfirm;
    element<HTMLSpanElement>('confirmation-message').textContent = pendingConfirm
      ? `危险命令需确认：${pendingConfirm.token}`
      : '';
    element<HTMLButtonElement>('confirm-danger-button').disabled =
      !pendingConfirm || !canUse(context, 'execute');
    const conflict = store.state.conflict;
    element<HTMLDivElement>('conflict-panel').hidden = !conflict;
    element<HTMLParagraphElement>('conflict-message').textContent = conflict
      ? `${conflict.message} · r${conflict.fromRevision} → r${conflict.toRevision}`
      : '';
    renderer.setGeometry(store.state.geometry);
    renderer.setLayers(store.state.pendingChanges);
    renderer.setPreview(machine.state.previewElements);
    renderer.setPresence(store.state.presence);
    element<HTMLParagraphElement>('tool-prompt').textContent =
      `提示：${machine.prompt()} · 正交=${machine.state.ortho ? '开' : '关'} · ` +
      `栅格=${machine.state.snapMode === 'grid' ? '开' : '关'} · ` +
      `极轴=${machine.state.polar ? '开' : '关'}`;
    // 绘制期选项提示：与 PC CommandLine::updatePlaceholder 的分段提示一致。
    element<HTMLParagraphElement>('command-hint').textContent =
      machine.state.activeTool === 'select' ? '' : formatOptionPrompt(DRAW_OPTIONS);
    renderPending();
    renderHistory();
    renderAudit();
  };

  const refresh = async (): Promise<void> => {
    if (!store.state.sessionId || !store.state.token) {
      return;
    }
    try {
      const session = await api.getSession(store.state.sessionId);
      const version = await api.getVersion(store.state.drawingId, session.revision);
      const pending = await api.listPendingChanges(store.state.sessionId);
      const sessionRole = await api.sessionRole(store.state.sessionId, store.state.clientId);
      // presence 通道尚未在后端落地；失败时保留现有前端状态，不影响正式图纸同步。
      const presence = await api.getPresence(store.state.sessionId)
        .catch(() => store.state.presence);
      const patch: Partial<AppState> = {
        revision: session.revision,
        mainClientId: session.mainClientId,
        mainUserId: session.mainUserId,
        pendingChanges: pending.changes,
        sessionRole,
        effectiveRole: sessionRole.role,
        presence,
      };
      // 本地尚未提交的绘制不能被轮询拉取的正式版本覆盖；
      // 提交成功后再恢复以服务端正式版本为准。
      if (!localGeometryDirty) {
        patch.geometry = asGeometry(JSON.parse(version.geometryJson));
      }
      // 最近 2 秒内的用户动作反馈不被轮询覆盖，避免"执行成功"提示瞬间消失。
      if (Date.now() - lastActionAt > 2000) {
        patch.statusMessage = `synced ${pending.count} pending layer(s)`;
      }
      store.patch(patch);
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const loadHistory = async (): Promise<void> => {
    try {
      const result = await api.listVersions(store.state.drawingId);
      store.patch({
        versions: result.versions,
        selectedVersion: result.versions[result.versions.length - 1] ?? null,
        statusMessage: `loaded ${result.count} immutable version(s)`,
      });
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const showDiff = async (toRevision: number): Promise<void> => {
    const versions = store.state.versions;
    if (versions.length === 0) {
      store.patch({ statusMessage: 'load history first' });
      return;
    }
    const fromRevision = versions[0].revision;
    try {
      const diff = await api.versionDiff(store.state.drawingId, fromRevision, toRevision);
      store.patch({
        versionDiff: {
          fromRevision: diff.fromRevision,
          toRevision: diff.toRevision,
          identical: diff.identical,
        },
        statusMessage: `diff r${fromRevision} -> r${toRevision} readOnly=${diff.readOnly}`,
      });
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const loadAudit = async (): Promise<void> => {
    if (!store.state.sessionId) {
      store.patch({ statusMessage: 'no active session' });
      return;
    }
    const actionText = element<HTMLInputElement>('audit-action').value;
    const filters: { action?: number; actorUserId?: string; targetId?: string } = {};
    if (actionText.trim() !== '') {
      const parsed = Number(actionText);
      if (Number.isFinite(parsed)) filters.action = parsed;
    }
    const actor = element<HTMLInputElement>('audit-actor').value;
    const target = element<HTMLInputElement>('audit-target').value;
    if (actor.trim() !== '') filters.actorUserId = actor;
    if (target.trim() !== '') filters.targetId = target;
    try {
      const result = await api.queryAudit(store.state.sessionId, filters);
      store.patch({
        auditRecords: result.records,
        statusMessage: `loaded ${result.count} audit record(s)`,
      });
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const openLoginModal = (): void => {
    element<HTMLDivElement>('login-modal').hidden = false;
  };
  const closeLoginModal = (): void => {
    element<HTMLDivElement>('login-modal').hidden = true;
  };

  const login = async (): Promise<void> => {
    try {
      const result = await api.login(
        element<HTMLInputElement>('login-username').value,
        element<HTMLInputElement>('login-password').value,
      );
      api.setToken(result.token);
      store.patch({
        token: result.token,
        userId: result.userId,
        role: result.role,
        username: element<HTMLInputElement>('login-username').value,
        statusMessage: `logged in as ${result.role}`,
      });
      element<HTMLParagraphElement>('auth-status').textContent = `PASS token=${result.token}`;
      closeLoginModal();
      await refresh();
    } catch (error) {
      element<HTMLParagraphElement>('auth-status').textContent = `FAIL ${(error as Error).message}`;
    }
  };

  const createSession = async (): Promise<void> => {
    const sessionId = element<HTMLInputElement>('session-id').value || 'session-web-1';
    const clientId = element<HTMLInputElement>('client-id').value || 'client-web-a';
    store.patch({ sessionId, clientId });
    try {
      await api.createSession(sessionId, store.state.drawingId, clientId, store.state.userId);
      await refresh();
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const joinSession = async (): Promise<void> => {
    const sessionId = element<HTMLInputElement>('session-id').value || 'session-web-1';
    const clientId = element<HTMLInputElement>('client-id').value || 'client-web-a';
    store.patch({ sessionId, clientId });
    await refresh();
  };

  // 统一命令执行入口：菜单 / 命令行 / 命令面板 / 画布四条路径共用。
  // 打点防止轮询覆盖反馈；成功执行后标记本地几何脏，避免 refresh 把命令结果回滚成正式版本。
  const runToken = async (
    token: string,
    source: CommandSource,
    confirmed = false,
  ) => {
    markAction();
    const result = await bus.runToken(token, { source, confirmed });
    if (result.ok) localGeometryDirty = true;
    return result;
  };

  // 危险命令二次确认入口：同样打点 + 保护本地几何。
  const confirmPendingCommand = async () => {
    markAction();
    const result = await bus.confirmPending();
    if (result.ok) localGeometryDirty = true;
    return result;
  };

  // 菜单命令：无参数即可执行的命令直接走总线；需要参数的命令回填命令行并聚焦，
  // 让用户补全参数后执行（核心 CommandInterpreter 负责参数解析，前端不重复实现）。
  const runMenuCommand = async (name: string): Promise<void> => {
    const result = await runToken(name, 'menu');
    if (!result.ok && (result.code === 'INVALID_ARGUMENT' || result.code === 2)) {
      const input = element<HTMLInputElement>('command-input');
      input.value = `${name} `;
      input.focus();
      store.patch({ statusMessage: `命令「${name}」需要参数，已填入命令行，请补全后执行` });
    }
  };

  // ---- PC CommandLine 对齐：会话历史 / Tab 补全 / 绘制期选项与坐标注入 ----
  // 历史与 AppSettings.recentCommands 对齐：sessionStorage，最多 50 条。
  const commandHistory = new CommandHistory(
    typeof sessionStorage === 'undefined' ? null : sessionStorage,
  );
  let completionNames: string[] = [];
  let lastInputPoint: Point | null = null;

  const loadCompletions = async (): Promise<string[]> => {
    if (completionNames.length > 0) return completionNames;
    try {
      const catalog = await api.listCommands();
      completionNames = catalog.commands;
    } catch {
      completionNames = commandEntries.map((entry) => entry.name);
    }
    return completionNames;
  };

  // 绘制期选项：与 PC GraphicsView::applyCommandOption 的 U=放弃上一点 / C=闭合一致。
  const applyDrawOption = (key: string): void => {
    const result = key === 'ENTER'
      ? machine.onOption('ENTER')
      : key === 'ESC' ? machine.onOption('ESC') : { cancel: false };
    if (key === 'U') {
      machine.state.pendingPts.pop();
      machine.state.previewElements = [];
      renderer.setPreview([]);
    } else if (key === 'C' && machine.state.pendingPts.length >= 2) {
      machine.state.pendingPts.push({ ...machine.state.pendingPts[0] });
    } else if (key === 'ESC') {
      lastInputPoint = null;
    }
    renderer.setPreview(machine.state.previewElements);
    if (result.token) void runToken(result.token, 'command-line');
  };

  // 坐标字符串不在此解析：后端核心 SketchModel::parsePointToWorld 是唯一换算入口。
  const injectCoordinate = async (text: string): Promise<boolean> => {
    const base = lastInputPoint ?? { x: 0, y: 0 };
    try {
      const parsed = await api.parsePoint(text, base.x, base.y);
      if (!parsed.point) return false;
      const point = { x: parsed.point.x, y: parsed.point.y };
      lastInputPoint = point;
      const result = machine.onPoint(point, context());
      renderer.setPreview(machine.state.previewElements);
      markAction();
      store.patch({ statusMessage: `>> ${text}  [坐标输入]` });
      if (result.token) void runToken(result.token, 'command-line');
      return true;
    } catch {
      return false;
    }
  };

  const submitCommandLine = async (): Promise<void> => {
    const input = element<HTMLInputElement>('command-input');
    const raw = input.value.trim();

    // 空输入：重复上一条成功命令（对应 AutoCAD 空格/回车重复）。
    if (!raw) {
      const last = commandHistory.last;
      input.value = '';
      if (last) {
        commandHistory.add(last);
        await runToken(last, 'command-line');
      }
      return;
    }

    // 绘制期：选项关键字优先，其次坐标；两者都不命中才按整行命令执行。
    if (machine.state.activeTool !== 'select') {
      const key = matchOption(raw, DRAW_OPTIONS);
      if (key) {
        commandHistory.add(raw);
        applyDrawOption(key);
        markAction();
        input.value = '';
        store.patch({ statusMessage: `>> ${raw}  [选项 ${key}]` });
        return;
      }
      if (await injectCoordinate(raw)) {
        commandHistory.add(raw);
        input.value = '';
        return;
      }
    }

    commandHistory.add(raw);
    input.value = '';
    await runToken(raw, 'command-line');
  };

  const runCommand = async (
    command: string,
    source: CommandSource = 'command-line',
  ): Promise<void> => {
    commandHistory.add(command);
    await runToken(command, source);
  };

  // AI 三形态（function calling / structured JSON / 裸命令行）由后端 resolve 归一，
  // 再统一路由到 runToken；危险命令因此走同一 CONFIRMATION_REQUIRED 二次确认流程。
  const runAi = async (): Promise<void> => {
    markAction();
    try {
      const resolved = await api.aiComplete(element<HTMLInputElement>('ai-prompt').value, false, true);
      if (!resolved.command) {
        store.patch({ statusMessage: resolved.message || 'AI 未返回可执行命令' });
        return;
      }
      const result = await runToken(resolved.command, 'ai');
      if (result.ok) {
        commandHistory.add(resolved.command);
        store.patch({ statusMessage: `AI ${resolved.source}: ${resolved.command}` });
      }
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const runStdPart = async (): Promise<void> => {
    lastActionAt = Date.now();
    // 菜单式动作只组装 PC 命令 token，参数解析仍由核心 CommandInterpreter 完成。
    const type = element<HTMLInputElement>('stdpart-type').value;
    const spec = element<HTMLInputElement>('stdpart-spec').value;
    await runToken(`stdpart ${type} ${spec}`.trim(), 'menu');
  };

  const submitPending = async (): Promise<void> => {
    if (!store.state.sessionId) {
      store.patch({ statusMessage: 'no active session' });
      return;
    }
    const nonce = `${Date.now()}-${Math.floor(Math.random() * 100000)}`;
    const change: PendingChange = {
      changeId: `change-${store.state.clientId}-${nonce}`,
      layerId: `layer-${store.state.clientId}`,
      authorUserId: store.state.userId,
      authorClientId: store.state.clientId,
      clientId: store.state.clientId,
      payloadJson: JSON.stringify(store.state.geometry),
      contentHash: `hash-${nonce}`,
      idempotencyKey: `idem-${store.state.clientId}-${nonce}`,
      expectedRevision: store.state.revision,
      status: 'pending',
    };
    try {
      await api.submitChange(store.state.sessionId, change);
      localGeometryDirty = false;
      store.patch({ conflict: null });
      await refresh();
    } catch (error) {
      if (isConflictError(error)) {
        const fromRevision = change.expectedRevision;
        await refresh();
        const conflict = conflictFromError(error, change.changeId, fromRevision, store.state.revision)!;
        store.patch({ conflict, statusMessage: `conflict: ${conflict.message}` });
      } else {
        store.patch({ statusMessage: (error as Error).message });
      }
    }
  };

  const confirmChange = async (change: PendingChange): Promise<void> => {
    try {
      await api.confirmChange(store.state.sessionId, change.changeId, store.state.clientId);
      store.patch({ conflict: null });
      await refresh();
    } catch (error) {
      if (isConflictError(error)) {
        const fromRevision = change.expectedRevision;
        await refresh();
        const conflict = conflictFromError(error, change.changeId, fromRevision, store.state.revision)!;
        store.patch({ conflict, statusMessage: `conflict: ${conflict.message}` });
      } else {
        store.patch({ statusMessage: (error as Error).message });
      }
    }
  };

  const rejectChange = async (change: PendingChange): Promise<void> => {
    try {
      await api.rejectChange(store.state.sessionId, change.changeId, store.state.clientId);
      store.patch({ conflict: null });
      await refresh();
    } catch (error) {
      if (isConflictError(error)) {
        const fromRevision = change.expectedRevision;
        await refresh();
        const conflict = conflictFromError(error, change.changeId, fromRevision, store.state.revision)!;
        store.patch({ conflict, statusMessage: `conflict: ${conflict.message}` });
      } else {
        store.patch({ statusMessage: (error as Error).message });
      }
    }
  };

  const save = async (): Promise<void> => {
    const geometryJson = JSON.stringify(store.state.geometry);
    try {
      await api.saveDocument(
        store.state.drawingId,
        store.state.revision + 1,
        geometryJson,
        `hash-web-${store.state.revision + 1}`,
      );
      store.patch({ revision: store.state.revision + 1, statusMessage: 'saved formal version' });
      await refresh();
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const exportDrawing = async (): Promise<void> => {
    try {
      await api.exportVersion(
        store.state.sessionId,
        store.state.drawingId,
        store.state.revision,
        `web-export-r${store.state.revision}.json`,
      );
      store.patch({ statusMessage: `exported revision ${store.state.revision}` });
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  const transfer = async (): Promise<void> => {
    try {
      await api.transferMainClient(
        store.state.sessionId,
        store.state.clientId,
        element<HTMLInputElement>('transfer-client').value,
        element<HTMLInputElement>('transfer-user').value,
      );
      await refresh();
    } catch (error) {
      store.patch({ statusMessage: (error as Error).message });
    }
  };

  element<HTMLButtonElement>('login-button').addEventListener('click', () => { markAction(); void login(); });
  element<HTMLButtonElement>('login-open-button').addEventListener('click', openLoginModal);
  element<HTMLButtonElement>('login-close').addEventListener('click', closeLoginModal);
  element<HTMLInputElement>('login-password').addEventListener('keydown', (event) => {
    if (event.key === 'Enter') { markAction(); void login(); }
  });
  element<HTMLButtonElement>('create-session-button').addEventListener('click', () => { markAction(); void createSession(); });
  element<HTMLButtonElement>('join-session-button').addEventListener('click', () => { markAction(); void joinSession(); });
  element<HTMLButtonElement>('execute-command-button').addEventListener('click', () => {
    void submitCommandLine();
  });
  // PC CommandLine::keyPressEvent 对齐：Enter 提交 / Tab 补全 / ↑↓ 历史 / 空输入空格重复。
  element<HTMLInputElement>('command-input').addEventListener('keydown', async (event) => {
    const input = event.currentTarget as HTMLInputElement;
    if (event.key === 'Enter') {
      event.preventDefault();
      void submitCommandLine();
      return;
    }
    if (event.key === 'Tab') {
      event.preventDefault();
      const names = await loadCompletions();
      const prefix = input.value.trim().toLowerCase();
      const candidates = names.filter((name) => name.toLowerCase().startsWith(prefix));
      if (candidates.length > 0) {
        const completed = completePrefix(candidates, input.value);
        input.value = completed;
        element<HTMLParagraphElement>('command-hint').textContent =
          candidates.length === 1 ? '' : `候选: ${candidates.slice(0, 8).join(' ')}`;
      }
      return;
    }
    if (event.key === 'ArrowUp' || event.key === 'ArrowDown') {
      event.preventDefault();
      const value = event.key === 'ArrowUp' ? commandHistory.previous() : commandHistory.next();
      if (value !== null) input.value = value;
      return;
    }
    if (event.key === ' ' && input.value.trim() === '') {
      event.preventDefault();
      void submitCommandLine();
    }
  });
  element<HTMLButtonElement>('confirm-danger-button').addEventListener('click', () => {
    void confirmPendingCommand();
  });
  element<HTMLButtonElement>('ai-run-button').addEventListener('click', () => void runAi());
  element<HTMLButtonElement>('stdpart-button').addEventListener('click', () => void runStdPart());
  element<HTMLButtonElement>('submit-change-button').addEventListener('click', () => { markAction(); void submitPending(); });
  element<HTMLButtonElement>('save-button').addEventListener('click', () => { markAction(); void save(); });
  element<HTMLButtonElement>('export-button').addEventListener('click', () => { markAction(); void exportDrawing(); });
  element<HTMLButtonElement>('transfer-button').addEventListener('click', () => { markAction(); void transfer(); });
  element<HTMLButtonElement>('load-history-button').addEventListener('click', () => { markAction(); void loadHistory(); });
  element<HTMLButtonElement>('load-audit-button').addEventListener('click', () => { markAction(); void loadAudit(); });
  element<HTMLButtonElement>('reload-conflict-button').addEventListener('click', async () => {
    markAction();
    await refresh();
    store.patch({ conflict: null, statusMessage: `reloaded to revision ${store.state.revision}` });
  });
  element<HTMLButtonElement>('language-button').addEventListener('click', () => {
    markAction();
    store.patch({ language: store.state.language === 'zh' ? 'en' : 'zh' });
  });

  // ---- M4：命令面板交互 ----
  element<HTMLButtonElement>('palette-button').addEventListener('click', openPalette);
  element<HTMLInputElement>('palette-input').addEventListener('input', renderPalette);
  element<HTMLInputElement>('palette-input').addEventListener('keydown', (event) => {
    const list = element<HTMLUListElement>('palette-list');
    const count = list.children.length;
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
      event.preventDefault();
      const dir = event.key === 'ArrowDown' ? 1 : -1;
      paletteSelected = (paletteSelected + dir + count) % count;
      highlightPalette();
    } else if (event.key === 'Enter') {
      event.preventDefault();
      const selected = list.children[paletteSelected] as HTMLLIElement | undefined;
      if (selected?.dataset.command) executePaletteCommand(selected.dataset.command);
    } else if (event.key === 'Escape') {
      element<HTMLDivElement>('command-palette').hidden = true;
    }
  });
  document.addEventListener('keydown', (event) => {
    if (event.ctrlKey && event.shiftKey && (event.key === 'P' || event.key === 'p')) {
      event.preventDefault();
      openPalette();
    }
  });
  // 菜单点击外部区域时收起所有展开的下拉（不干扰画布/面板交互）。
  document.addEventListener('click', (event) => {
    const menubar = document.getElementById('menubar');
    if (menubar && !menubar.contains(event.target as Node)) {
      closeAllMenus();
    }
  });

  // 平台无关状态机驱动画布：选择/夹点、绘制预览、正交/栅格/极轴/对象捕捉。
  let dragging = false;
  let panning = false;
  let rightMoved = false;
  let lastX = 0;
  let lastY = 0;
  let moved = false;
  let lastPresenceAt = 0;
  let gripTarget: { index: number; id: number; start: Point; original: GeometryElement } | null = null;
  const toolSelect = element<HTMLSelectElement>('canvas-tool');

  // 画布平移（鼠标右键拖拽，与 PC 端一致）：dx/dy 为 NDC 增量，
  // 着色器对 x 乘 aspect，因此 offset 的 x 分量需除以 aspect 保持一致像素步长。
  const panByNdc = (dx: number, dy: number): void => {
    const snapshot = renderer.snapshot();
    renderer.pan(dx / snapshot.aspect, dy);
  };

  const context = (): InteractionContext => ({
    geometry: store.state.geometry,
    scale: renderer.snapshot().scale,
    tolerancePx: 8,
    gridStep: 10,
  });

  const worldPoint = (event: PointerEvent): Point => {
    const width = canvas.clientWidth || canvas.width;
    const height = canvas.clientHeight || canvas.height;
    const nx = (event.offsetX / width) * 2 - 1;
    const ny = 1 - (event.offsetY / height) * 2;
    const snapshot = renderer.snapshot();
    return {
      x: (nx / snapshot.aspect - snapshot.offsetX) / snapshot.scale,
      y: (ny - snapshot.offsetY) / snapshot.scale,
    };
  };

  const applyOption = (key: string): void => {
    const result = machine.onOption(key);
    if (result.token) void runToken(result.token, 'canvas');
    markAction();
    store.patch({ statusMessage: `${key} · ${machine.prompt()}` });
  };

  const publishPresence = (point?: Point): void => {
    if (!store.state.sessionId) return;
    const now = Date.now();
    if (now - lastPresenceAt < 500) return;
    lastPresenceAt = now;
    const presence: PresenceState = {
      members: [store.state.clientId],
      cursors: point ? [{
        userId: store.state.userId,
        clientId: store.state.clientId,
        username: store.state.username,
        x: point.x,
        y: point.y,
      }] : [],
      selections: machine.state.selectedIds.length ? [{
        userId: store.state.userId,
        clientId: store.state.clientId,
        ids: [...machine.state.selectedIds],
      }] : [],
      drafts: machine.state.previewElements.length ? [{
        clientId: store.state.clientId,
        elements: machine.state.previewElements.map((element) => ({ ...element })),
      }] : [],
    };
    void api.publishPresence(store.state.sessionId, presence).catch(() => undefined);
  };

  const nearestGrip = (point: Point): { index: number; id: number; original: GeometryElement } | null => {
    const tolerance = 8 / Math.max(renderer.snapshot().scale, 1e-6);
    let best: { index: number; id: number; original: GeometryElement } | null = null;
    let bestDistance = tolerance;
    store.state.geometry.elements.forEach((element, index) => {
      for (const p of element.points ?? []) {
        const d = Math.hypot(point.x - p.x, point.y - p.y);
        if (d <= bestDistance) {
          bestDistance = d;
          best = { index, id: (element.id as number | undefined) ?? index + 1, original: element };
        }
      }
    });
    return best;
  };

  const shiftedElement = (element: GeometryElement, dx: number, dy: number): GeometryElement => ({
    ...element,
    points: element.points?.map((p) => ({ x: p.x + dx, y: p.y + dy })),
    x1: element.x1 === undefined ? undefined : element.x1 + dx,
    y1: element.y1 === undefined ? undefined : element.y1 + dy,
    x2: element.x2 === undefined ? undefined : element.x2 + dx,
    y2: element.y2 === undefined ? undefined : element.y2 + dy,
  });

  // 统一绘图菜单与画布工具栏：两者都从同一命令目录的「绘图」分组生成，
  // 避免工具栏只有 line/circle/arc/rect 而菜单有上百项导致内容不一致。
  const buildCanvasTools = (): void => {
    const drawing = commandsByCategory().get('绘图') ?? [];
    const options = [
      { value: 'select', label: '选择' },
      ...drawing.map((entry) => ({ value: entry.name, label: entry.zhName || entry.name })),
    ];
    const previous = toolSelect.value || 'select';
    toolSelect.innerHTML = '';
    for (const option of options) {
      const node = document.createElement('option');
      node.value = option.value;
      node.textContent = option.label;
      toolSelect.appendChild(node);
    }
    if (options.some((option) => option.value === previous)) toolSelect.value = previous;
  };

  toolSelect.addEventListener('change', (event) => {
    markAction();
    const name = (event.target as HTMLSelectElement).value;
    const tool = name === 'select' ? 'select' : TOOL_COMMANDS[name];
    if (tool) {
      machine.onActivate(tool);
      gripTarget = null;
      store.patch({ statusMessage: `tool ${tool}`, pendingConfirmation: null });
    } else {
      // 绘图分组里的非交互命令与绘图菜单点击行为保持一致。
      void runMenuCommand(name);
    }
  });

  element<HTMLButtonElement>('clear-button').addEventListener('click', () => {
    // 显式用户点击即视为确认意图，直接以 confirmed 执行 clear，
    // 避免危险命令确认面板藏于侧栏导致"清空无效"。
    void runToken('clear', 'canvas', true).then((result) => {
      if (result.ok) {
        machine.onActivate('select');
        toolSelect.value = 'select';
        renderer.select(null);
      }
    });
  });
  for (const [id, key] of [
    ['ortho-button', 'F8'],
    ['grid-button', 'F9'],
    ['polar-button', 'P'],
    ['osnap-button', 'ENDPOINT'],
  ]) {
    element<HTMLButtonElement>(id).addEventListener('click', () => applyOption(key));
  }
  window.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') {
      // Esc 优先收起展开的菜单；若没有展开的菜单再取消当前绘制。
      if (allMenus().some((menu) => menu.open)) {
        closeAllMenus();
        return;
      }
    }
    const key = event.key === 'Escape' ? 'ESC'
      : event.key === 'Enter' ? 'ENTER'
        : event.key.toUpperCase();
    if (['F8', 'F9', 'P', 'ESC', 'ENTER'].includes(key)) {
      event.preventDefault();
      applyOption(key);
    }
  });
  canvas.addEventListener('contextmenu', (event) => {
    event.preventDefault();
    // 右键拖拽平移时不打断当前绘制；纯右键点击（未移动）才取消。
    if (!rightMoved) {
      machine.onCancel();
      gripTarget = null;
      store.patch({ statusMessage: machine.prompt() });
    }
  });

  canvas.addEventListener('pointerdown', (event) => {
    if (event.button === 2) {
      panning = true; rightMoved = false;
      lastX = event.offsetX; lastY = event.offsetY;
      canvas.setPointerCapture(event.pointerId);
      return;
    }
    dragging = true; moved = false;
    lastX = event.offsetX; lastY = event.offsetY;
    canvas.setPointerCapture(event.pointerId);
  });
  canvas.addEventListener('pointermove', (event) => {
    const world = worldPoint(event);
    if (panning) {
      const width = canvas.clientWidth || canvas.width;
      const height = canvas.clientHeight || canvas.height;
      const dx = (event.offsetX - lastX) / (width / 2);
      const dy = (lastY - event.offsetY) / (height / 2);
      if (Math.abs(dx) + Math.abs(dy) > 0.001) rightMoved = true;
      panByNdc(dx, dy);
      lastX = event.offsetX; lastY = event.offsetY;
      return;
    }
    if (dragging && machine.state.activeTool === 'select' && gripTarget) {
      const dx = world.x - gripTarget.start.x;
      const dy = world.y - gripTarget.start.y;
      if (Math.abs(dx) + Math.abs(dy) > 1e-6) moved = true;
      machine.state.previewElements = [shiftedElement(gripTarget.original, dx, dy)];
      renderer.setPreview(machine.state.previewElements);
      lastX = event.offsetX; lastY = event.offsetY;
      publishPresence(world);
      return;
    }
    if (dragging && machine.state.activeTool === 'select') {
      const width = canvas.clientWidth || canvas.width;
      const height = canvas.clientHeight || canvas.height;
      const dx = (event.offsetX - lastX) / (width / 2);
      const dy = (lastY - event.offsetY) / (height / 2);
      if (Math.abs(dx) + Math.abs(dy) > 0.001) moved = true;
      panByNdc(dx, dy);
    } else {
      machine.onMove(world, context());
      renderer.setPreview(machine.state.previewElements);
    }
    lastX = event.offsetX; lastY = event.offsetY;
    publishPresence(world);
  });
  canvas.addEventListener('pointerup', (event) => {
    if (panning) {
      panning = false;
      return;
    }
    if (!dragging) return;
    dragging = false;
    const world = worldPoint(event);

    if (machine.state.activeTool === 'select') {
      if (gripTarget && moved) {
        const dx = world.x - gripTarget.start.x;
        const dy = world.y - gripTarget.start.y;
        const id = gripTarget.id;
        gripTarget = null;
        machine.state.previewElements = [];
        localGeometryDirty = true;
        void runToken(`select_entity ${id}`, 'canvas')
          .then(() => runToken(`move ${dx.toFixed(3)} ${dy.toFixed(3)}`, 'canvas'));
        store.patch({ statusMessage: `grip move submitted #${id}` });
        return;
      }
      if (!moved) {
        const nx = (event.offsetX / (canvas.clientWidth || canvas.width)) * 2 - 1;
        const ny = 1 - (event.offsetY / (canvas.clientHeight || canvas.height)) * 2;
        renderer.select(renderer.pick(nx, ny));
        const index = renderer.snapshot().selectedIndex;
        machine.state.selectedIds = index === null ? []
          : [(store.state.geometry.elements[index]?.id as number | undefined) ?? index + 1];
        const grip = nearestGrip(world);
        gripTarget = grip ? { ...grip, start: world } : null;
        store.patch({ statusMessage: grip
          ? `grip #${grip.id}` : (index === null ? 'no element selected' : `selected #${index}`) });
      }
      return;
    }

    if (moved) return;
    const result = machine.onPress(world, context());
    renderer.setPreview(machine.state.previewElements);
    if (result.token) {
      void runToken(result.token, 'canvas');
      if (store.state.sessionId) {
        void api.publishDraft(store.state.sessionId, store.state.clientId, [])
          .catch(() => undefined);
      }
    } else {
      store.patch({ statusMessage: machine.prompt() });
    }
  });
  canvas.addEventListener('dblclick', (event) => {
    event.preventDefault();
    applyOption('ENTER');
  });
  canvas.addEventListener('wheel', (event) => {
    event.preventDefault();
    renderer.zoom(event.deltaY < 0 ? 1.12 : 0.89);
  }, { passive: false });

  // 画布尺寸随布局变化（初始布局、窗口缩放）时同步 WebGL 视口与 aspect，
  // 保证鼠标拾取/平移与渲染一致。ResizeObserver 在 jsdom 中不存在，需守卫。
  if (typeof ResizeObserver !== 'undefined') {
    const resizeObserver = new ResizeObserver(() => renderer.resize());
    resizeObserver.observe(canvas);
  }
  window.addEventListener('resize', () => renderer.resize());
  store.subscribe(render);
  window.setInterval(() => void refresh(), POLL_INTERVAL_MS);
  buildMenubar();
  buildCanvasTools();
  void loadCompletions(); // 预热后端命令目录，Tab 首次补全无需等待
  render();
  return { renderer, machine, bus };
}


