// 命令行纯逻辑层：与 PC src/ui/CommandLine.cpp 与 src/core/CommandPrompt.h 对齐。
// 只处理选项匹配、补全前缀与历史游标，不接触 DOM / 网络 / WebGL，便于 Vitest 覆盖。
// 坐标语法（x,y / @dx,dy / d<a / @d<a）不在本层解析，统一交给后端核心。

export interface CommandOption {
  key: string;
  label: string;
}

// 绘制期选项关键字，沿用 PC CommandPrompt 的 "KEY/标签" 约定。
// Web 交互状态机当前支持：U=放弃上一点、C=闭合、ENTER=结束、ESC=取消。
export const DRAW_OPTIONS: CommandOption[] = [
  { key: 'U', label: '放弃' },
  { key: 'C', label: '闭合' },
  { key: 'ENTER', label: '结束' },
  { key: 'ESC', label: '取消' },
];

export function formatOptionPrompt(options: CommandOption[]): string {
  if (options.length === 0) return '';
  return `[${options.map((option) => `${option.key}/${option.label}`).join(' ')}]`;
}

/** 与 PC CommandPrompt::matchOption 一致：输入等于英文键或中文标签（大小写不敏感）。 */
export function matchOption(input: string, options: CommandOption[]): string | null {
  const text = input.trim().toLowerCase();
  if (!text) return null;
  for (const option of options) {
    if (option.key.toLowerCase() === text) return option.key;
    if (option.label.toLowerCase() === text) return option.key;
  }
  return null;
}

/** 与 PC CommandLine Tab 补全一致：唯一候选补空格；多候选只补最长公共前缀。 */
export function completePrefix(candidates: string[], prefix: string): string {
  if (candidates.length === 0) return prefix;
  if (candidates.length === 1) return `${candidates[0]} `;
  let common = candidates[0];
  for (const candidate of candidates.slice(1)) {
    while (common && !candidate.toLowerCase().startsWith(common.toLowerCase())) {
      common = common.slice(0, -1);
    }
  }
  return common.length > prefix.length ? common : prefix;
}

const HISTORY_KEY = 'sketchcad.recentCommands';
const HISTORY_LIMIT = 50;

type HistoryStorage = Pick<Storage, 'getItem' | 'setItem'>;

/** 命令历史：会话存储，上限 50 条，对齐 PC AppSettings 的 recentCommands。 */
export class CommandHistory {
  private items: string[] = [];
  private cursor = 0;

  constructor(private readonly storage: HistoryStorage | null = null) {
    this.load();
  }

  private load(): void {
    if (!this.storage) return;
    try {
      const raw = this.storage.getItem(HISTORY_KEY);
      const parsed: unknown = raw ? JSON.parse(raw) : [];
      this.items = Array.isArray(parsed)
        ? parsed.filter((item): item is string => typeof item === 'string' && item.length > 0).slice(-HISTORY_LIMIT)
        : [];
    } catch {
      this.items = [];
    }
    this.cursor = this.items.length;
  }

  private persist(): void {
    if (!this.storage) return;
    try {
      this.storage.setItem(HISTORY_KEY, JSON.stringify(this.items));
    } catch {
      // 隐私模式 / 配额不足时仅保留内存历史，不影响命令执行。
    }
  }

  get entries(): string[] {
    return [...this.items];
  }

  get last(): string {
    return this.items[this.items.length - 1] ?? '';
  }

  add(line: string): void {
    const trimmed = line.trim();
    if (!trimmed) return;
    if (this.items[this.items.length - 1] === trimmed) return;
    this.items.push(trimmed);
    if (this.items.length > HISTORY_LIMIT) this.items = this.items.slice(-HISTORY_LIMIT);
    this.cursor = this.items.length;
    this.persist();
  }

  resetCursor(): void {
    this.cursor = this.items.length;
  }

  previous(): string | null {
    if (this.items.length === 0) return null;
    if (this.cursor > 0) this.cursor -= 1;
    return this.items[this.cursor] ?? null;
  }

  next(): string | null {
    if (this.items.length === 0) return null;
    if (this.cursor < this.items.length - 1) {
      this.cursor += 1;
      return this.items[this.cursor] ?? null;
    }
    this.cursor = this.items.length;
    return '';
  }
}
