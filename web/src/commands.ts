import type { ApiClient } from './api';
import { canUse } from './permissions';
import { AppStore, type GeometryData } from './state';

export type CommandSource = 'menu' | 'canvas' | 'command-line' | 'ai';

export interface RunContext {
  source: CommandSource;
  confirmed?: boolean;
}

export interface RunResult {
  ok: boolean;
  code?: string | number;
  geometry?: GeometryData;
  confirmationRequired: boolean;
  message: string;
}

export interface CommandBus {
  runToken(token: string, context: RunContext): Promise<RunResult>;
  confirmPending(): Promise<RunResult>;
}

export function asGeometry(value: unknown): GeometryData {
  if (value && typeof value === 'object' && 'elements' in value) {
    return value as GeometryData;
  }
  return { schemaVersion: 1, engine: 'empty', deterministic: true, elements: [] };
}

function errorCode(error: unknown): string | number | undefined {
  const code = (error as { code?: string | number } | null)?.code;
  return code;
}

function errorMessage(error: unknown): string {
  return (error as { message?: string } | null)?.message ?? 'command failed';
}

/**
 * 统一命令总线：菜单、画布工具、命令行三条输入路径共用同一个 runToken。
 * 参数契约完全由 PC CommandInterpreter 负责；本模块只透传 token 字符串，
 * 不在前端重新解析坐标、别名或选项语法。
 */
export function createCommandBus(api: ApiClient, store: AppStore): CommandBus {
  const runToken = async (token: string, context: RunContext): Promise<RunResult> => {
    if (!canUse(store.permissionContext(), 'execute')) {
      const message = 'FORBIDDEN:execute';
      store.patch({ statusMessage: message });
      return { ok: false, code: 3, confirmationRequired: false, message };
    }

    try {
      const result = await api.executeCommand(token, context.confirmed === true);
      const geometry = asGeometry(result.geometry);
      store.patch({
        geometry,
        lastCommandGeometry: geometry,
        pendingConfirmation: null,
        statusMessage: `executed ${token}`,
      });
      return { ok: true, geometry, confirmationRequired: false, message: `executed ${token}` };
    } catch (error) {
      const code = errorCode(error);
      const message = errorMessage(error);
      if (String(code) === 'CONFIRMATION_REQUIRED') {
        store.patch({
          pendingConfirmation: { token, source: context.source, code: code ?? '', message },
          statusMessage: 'CONFIRMATION_REQUIRED',
        });
        return { ok: false, code, confirmationRequired: true, message };
      }
      store.patch({ statusMessage: message });
      return { ok: false, code, confirmationRequired: false, message };
    }
  };

  const confirmPending = async (): Promise<RunResult> => {
    const pending = store.state.pendingConfirmation;
    if (!pending) {
      return { ok: false, confirmationRequired: false, message: 'no pending confirmation' };
    }
    return runToken(pending.token, {
      source: pending.source as CommandSource,
      confirmed: true,
    });
  };

  return { runToken, confirmPending };
}
