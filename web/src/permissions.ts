// P9-08：与 backend/src/PermissionService.h 完全镜像的权限矩阵。
// 界面仅做即时提示，服务端仍是唯一权威校验点。
export type AccessAction =
  | 'read' | 'execute' | 'save' | 'submit' | 'confirm'
  | 'reject' | 'transfer' | 'export' | 'history' | 'audit'
  | 'join' | 'session';

export type AccessRole = 'readonly' | 'editor' | 'main_client' | 'admin';

export interface PermissionContext {
  role: string;
  isMainClient: boolean;
  // 服务端 sessionRole 返回的布尔字段；未取得时为 undefined，表示"未知、交由服务端裁决"。
  canConfirm?: boolean;
  canReject?: boolean;
  canTransfer?: boolean;
  canSubmit?: boolean;
  canSave?: boolean;
  canExport?: boolean;
}

const READ_ACTIONS: AccessAction[] = ['read', 'history', 'audit', 'join'];
const EDIT_ACTIONS: AccessAction[] = [
  'read', 'history', 'audit', 'join', 'execute', 'save', 'submit', 'export', 'session',
];
const MAIN_ACTIONS: AccessAction[] = [...EDIT_ACTIONS, 'confirm', 'reject', 'transfer'];

const MATRIX: Record<AccessRole, AccessAction[]> = {
  readonly: READ_ACTIONS,
  editor: EDIT_ACTIONS,
  main_client: MAIN_ACTIONS,
  admin: MAIN_ACTIONS,
};

/** 根据全局角色与会话主客户端身份推导有效角色。 */
export function effectiveRole(context: PermissionContext): AccessRole {
  if (context.role === 'admin') return 'admin';
  if (context.isMainClient) return 'main_client';
  if (context.role === 'editor') return 'editor';
  return 'readonly';
}

export function can(role: AccessRole, action: AccessAction): boolean {
  return MATRIX[role].includes(action);
}

// 需与服务端 sessionRole 布尔字段取交集的动作；其余动作仅用本地矩阵。
type ServerBooleanKey =
  | 'canConfirm' | 'canReject' | 'canTransfer'
  | 'canSubmit' | 'canSave' | 'canExport';

const SERVER_GATED: Partial<Record<AccessAction, ServerBooleanKey>> = {
  confirm: 'canConfirm',
  reject: 'canReject',
  transfer: 'canTransfer',
  submit: 'canSubmit',
  save: 'canSave',
  export: 'canExport',
};

/** 界面按钮可用性：本地矩阵 ∧ 服务端布尔字段。服务端仍独立校验。 */
export function canUse(context: PermissionContext, action: AccessAction): boolean {
  const local = can(effectiveRole(context), action);
  const serverKey = SERVER_GATED[action];
  if (!serverKey) {
    return local;
  }
  const serverValue = context[serverKey];
  return local && (serverValue === undefined ? true : serverValue);
}
