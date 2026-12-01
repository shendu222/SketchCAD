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
): ConflictState | null {
  if (error instanceof ApiError && error.code === 4) {
    return {
      message: error.message,
      changeId,
      fromRevision,
      toRevision,
    };
  }
  return null;
}
