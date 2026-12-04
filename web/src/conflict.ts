import { ApiError } from './api';
import type { ConflictState } from './state';

// M9：服务端乐观并发冲突（业务码 4 = Conflict）。
export function isConflictError(error: unknown): boolean {
  return error instanceof ApiError && error.code === 4;
}

// M9：把服务端 Conflict 映射为前端可恢复的冲突提示状态。
// 非冲突错误返回 null，交由调用方按普通错误处理。
export function conflictFromError(
  error: unknown,
  changeId: string,
  fromRevision: number,
  toRevision: number,
  entityIds: string[] = [],
): ConflictState | null {
  if (error instanceof ApiError && error.code === 4) {
    return {
      message: error.message,
      changeId,
      fromRevision,
      toRevision,
      entityIds,
    };
  }
  return null;
}

// M9：从本地几何中提取待确认变更涉及的图元 id。
// 用于实体级显式提示：两客户端同改一个图元时，冲突面板列出具体 id。
export function changedEntityIds(geometry: { elements?: Array<{ id?: number | string }> }): string[] {
  const ids: string[] = [];
  for (const element of geometry.elements ?? []) {
    if (element.id !== undefined) ids.push(String(element.id));
  }
  return ids;
}
