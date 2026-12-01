import { beforeEach, describe, expect, it, vi } from 'vitest';
import { mountApp } from '../src/ui';
import { ApiClient } from '../src/api';
import { AppStore } from '../src/state';
import type { WebGLRenderer } from '../src/webgl';
import type { PendingChange } from '../src/state';

const stubRenderer: WebGLRenderer = {
  init: () => true,
  setGeometry: () => undefined,
  setLayers: (_layers: PendingChange[]) => undefined,
  setPreview: () => undefined,
  setPresence: () => undefined,
  highlightLayer: () => undefined,
} as unknown as WebGLRenderer;

describe('P9-08 UI permission gating and history/audit panels', () => {
  beforeEach(() => {
    document.body.innerHTML = '<div id="root"></div>';
  });

  it('disables write buttons for readonly role', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'viewer' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    expect((document.getElementById('execute-command-button') as HTMLButtonElement).disabled).toBe(true);
    expect((document.getElementById('submit-change-button') as HTMLButtonElement).disabled).toBe(true);
    expect((document.getElementById('save-button') as HTMLButtonElement).disabled).toBe(true);
    expect((document.getElementById('export-button') as HTMLButtonElement).disabled).toBe(true);
    expect((document.getElementById('transfer-button') as HTMLButtonElement).disabled).toBe(true);
  });

  it('enables write buttons but not confirm for editor role', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor', mainClientId: 'client-web-b', clientId: 'client-web-a' });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    expect((document.getElementById('execute-command-button') as HTMLButtonElement).disabled).toBe(false);
    expect((document.getElementById('submit-change-button') as HTMLButtonElement).disabled).toBe(false);
    expect((document.getElementById('save-button') as HTMLButtonElement).disabled).toBe(false);
    expect((document.getElementById('transfer-button') as HTMLButtonElement).disabled).toBe(true);
  });

  it('enables confirm/reject/transfer for main client', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    store.patch({ role: 'editor', mainClientId: 'client-web-a', clientId: 'client-web-a' });
    const pending = [{
      changeId: 'change-1', layerId: 'layer-1', authorUserId: 'u-editor',
      authorClientId: 'client-web-b', clientId: 'client-web-b', payloadJson: '{}', contentHash: 'h',
      idempotencyKey: 'idem-1', expectedRevision: 7, status: 'pending',
    }];
    store.patch({ pendingChanges: pending });
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    expect((document.querySelector('.confirm-button') as HTMLButtonElement).disabled).toBe(false);
    expect((document.querySelector('.reject-button') as HTMLButtonElement).disabled).toBe(false);
    expect((document.getElementById('transfer-button') as HTMLButtonElement).disabled).toBe(false);
  });

  it('renders immutable history and audit rows from store state', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);
    store.patch({
      versions: [{
        revision: 7, contentHash: 'h7', createdBy: 'u-editor', geometryJson: '{}', immutable: true,
      }],
      auditRecords: [{
        auditId: 'audit-1', action: 1, actorUserId: 'u-editor', actorClientId: 'client-web-a',
        targetId: 'change-1', timestamp: '2026-11-29T00:00:00Z', detail: 'pending change submitted',
      }],
      versionDiff: { fromRevision: 7, toRevision: 8, identical: false },
    });

    expect(document.querySelector('.history-item')?.textContent).toContain('immutable');
    expect(document.querySelector('.audit-item')?.textContent).toContain('pending change submitted');
    expect(document.getElementById('version-diff')?.textContent).toContain('r7 → r8');
  });
});
