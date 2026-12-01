import { beforeEach, describe, expect, it } from 'vitest';
import { ApiClient, ApiError } from '../src/api';
import { conflictFromError, isConflictError } from '../src/conflict';
import { AppStore } from '../src/state';
import { mountApp } from '../src/ui';
import type { PendingChange } from '../src/state';
import type { WebGLRenderer } from '../src/webgl';

const stubRenderer = {
  init: () => true,
  setGeometry: () => undefined,
  setLayers: (_layers: PendingChange[]) => undefined,
  setPreview: () => undefined,
  setPresence: () => undefined,
  highlightLayer: () => undefined,
} as unknown as WebGLRenderer;

describe('M9 conflict classification and recovery state', () => {
  it('classifies Conflict (code 4) as a conflict error', () => {
    expect(isConflictError(new ApiError('version conflict', 200, 4))).toBe(true);
    expect(isConflictError(new ApiError('permission denied', 200, 3))).toBe(false);
    expect(isConflictError(new Error('network'))).toBe(false);
  });

  it('maps Conflict into recoverable ConflictState', () => {
    const state = conflictFromError(
      new ApiError('expected revision does not match server revision', 200, 4),
      'change-1',
      7,
      9,
    );
    expect(state).toEqual({
      message: 'expected revision does not match server revision',
      changeId: 'change-1',
      fromRevision: 7,
      toRevision: 9,
    });
  });

  it('returns null for non-conflict errors', () => {
    expect(conflictFromError(new ApiError('forbidden', 200, 3), 'c', 7, 8)).toBeNull();
  });
});

describe('M9 conflict panel rendering', () => {
  beforeEach(() => {
    document.body.innerHTML = '<div id="root"></div>';
  });

  it('hides conflict panel by default and shows it when conflict state is set', () => {
    const root = document.getElementById('root')!;
    const store = new AppStore();
    mountApp(root, new ApiClient('http://localhost:18080'), store, () => stubRenderer);

    expect((document.getElementById('conflict-panel') as HTMLElement).hidden).toBe(true);

    store.patch({
      conflict: {
        message: 'version conflict: reload before confirming',
        changeId: 'change-1',
        fromRevision: 7,
        toRevision: 9,
      },
    });

    expect((document.getElementById('conflict-panel') as HTMLElement).hidden).toBe(false);
    expect(document.getElementById('conflict-message')?.textContent).toContain('r7 → r9');
    expect(document.getElementById('reload-conflict-button')).not.toBeNull();
  });
});
