import { describe, expect, it } from 'vitest';
import { can, canUse, effectiveRole } from '../src/permissions';

describe('P9-08 permission matrix', () => {
  it('readonly can read history and audit but cannot write', () => {
    expect(can('readonly', 'read')).toBe(true);
    expect(can('readonly', 'history')).toBe(true);
    expect(can('readonly', 'audit')).toBe(true);
    expect(can('readonly', 'execute')).toBe(false);
    expect(can('readonly', 'submit')).toBe(false);
    expect(can('readonly', 'confirm')).toBe(false);
    expect(can('readonly', 'export')).toBe(false);
  });

  it('editor can execute/save/submit/export but cannot confirm/reject/transfer', () => {
    expect(can('editor', 'execute')).toBe(true);
    expect(can('editor', 'save')).toBe(true);
    expect(can('editor', 'submit')).toBe(true);
    expect(can('editor', 'export')).toBe(true);
    expect(can('editor', 'confirm')).toBe(false);
    expect(can('editor', 'reject')).toBe(false);
    expect(can('editor', 'transfer')).toBe(false);
  });

  it('main_client gains confirm/reject/transfer from session identity', () => {
    expect(can('main_client', 'confirm')).toBe(true);
    expect(can('main_client', 'transfer')).toBe(true);
    expect(canUse({ role: 'editor', isMainClient: true }, 'confirm')).toBe(true);
    expect(effectiveRole({ role: 'editor', isMainClient: true })).toBe('main_client');
  });

  it('admin overrides every action', () => {
    expect(effectiveRole({ role: 'admin', isMainClient: false })).toBe('admin');
    for (const action of ['execute', 'confirm', 'reject', 'transfer', 'export', 'audit'] as const) {
      expect(can('admin', action)).toBe(true);
    }
  });

  it('unknown viewer role falls back to readonly', () => {
    expect(effectiveRole({ role: 'viewer', isMainClient: false })).toBe('readonly');
    expect(canUse({ role: 'viewer', isMainClient: false }, 'submit')).toBe(false);
  });

  it('server boolean flags intersect with local matrix for gated actions', () => {
    // 本地身份满足、但服务端布尔为 false 时，按钮必须禁用。
    expect(canUse({ role: 'editor', isMainClient: true, canConfirm: false }, 'confirm')).toBe(false);
    expect(canUse({ role: 'editor', isMainClient: true, canConfirm: true }, 'confirm')).toBe(true);
    // admin 覆盖确认：服务端布尔为 true 时放行。
    expect(canUse({ role: 'admin', isMainClient: false, canConfirm: true }, 'confirm')).toBe(true);
    expect(canUse({ role: 'admin', isMainClient: false, canConfirm: false }, 'confirm')).toBe(false);
    // 非主客户端 editor：本地矩阵即拒绝，即使服务端布尔缺失/为真也不放行。
    expect(canUse({ role: 'editor', isMainClient: false, canConfirm: true }, 'confirm')).toBe(false);
  });

  it('ungated actions ignore server booleans and use local matrix only', () => {
    expect(canUse({ role: 'editor', isMainClient: false }, 'execute')).toBe(true);
    expect(canUse({ role: 'viewer', isMainClient: false }, 'execute')).toBe(false);
  });
});
