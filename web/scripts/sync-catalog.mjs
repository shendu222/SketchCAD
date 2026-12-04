#!/usr/bin/env node
// 单一数据源同步脚本：从 PC 端数据源生成 Web 端数据文件，禁止在 Web 手工维护第二份菜单/命令清单。
//   - config/command_catalog.json   → web/src/data/commandCatalog.json（命令：name/zhName/category/summary/shortcut/aliases）
//   - src/core/FeatureMenu.cpp      → web/src/data/featureMenu.json（功能：id/group/title/tip）
//   - src/core/AliasTable.cpp       → 命令条目的 aliases 字段（别名通道，PC AliasTable::defaultAliases 静态映射）
// 用法：node web/scripts/sync-catalog.mjs
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, '..', '..');
const outDir = resolve(here, '..', 'src', 'data');

function readCommandCatalog() {
  const raw = readFileSync(resolve(root, 'config', 'command_catalog.json'), 'utf-8');
  const data = JSON.parse(raw);
  const commands = (data.commands ?? []).map((command) => {
    const fields = {};
    for (const p of command.parameters ?? []) {
      if (p && p.name) fields[p.name] = p.value;
    }
    return {
      name: fields.name ?? command.key,
      zhName: fields.zhName ?? '',
      category: fields.category ?? '其他',
      summary: fields.summary ?? '',
      shortcut: fields.shortcut ?? '',
    };
  });
  return commands;
}

// PC 别名表（src/core/AliasTable.cpp defaultAliases 的静态映射）：
//   d["l"] = "line";  →  alias "l" 解析到命令 "line"
// 命令面板别名通道（PC PaletteEntry.alias，基分 80）与命令行 Tab 补全共用。
function readAliasTable() {
  const raw = readFileSync(resolve(root, 'src', 'core', 'AliasTable.cpp'), 'utf-8');
  const re = /d\["([^"]+)"\]\s*=\s*"([^"]+)"/g;
  const map = new Map();
  let match;
  while ((match = re.exec(raw)) !== null) {
    const alias = match[1].toLowerCase();
    const command = match[2].toLowerCase();
    // 后写覆盖（与 C++ QMap operator= 语义一致）
    map.set(alias, command);
  }
  return map;
}

function readFeatureMenu() {
  const raw = readFileSync(resolve(root, 'src', 'core', 'FeatureMenu.cpp'), 'utf-8');
  // 目录行格式：{ FeatureId::CenterLine, "分组", "标题", "提示" },
  const re = /\{\s*FeatureId::(\w+)\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*\}/g;
  const entries = [];
  let match;
  while ((match = re.exec(raw)) !== null) {
    entries.push({ id: match[1], group: match[2], title: match[3], tip: match[4] });
  }
  return entries;
}

mkdirSync(outDir, { recursive: true });
const commands = readCommandCatalog();
const features = readFeatureMenu();
const aliasMap = readAliasTable();

// 每个命令挂上指向它的全部别名（排序稳定，便于测试断言）。
const aliasesByCommand = new Map();
for (const [alias, command] of aliasMap) {
  const list = aliasesByCommand.get(command) ?? [];
  list.push(alias);
  aliasesByCommand.set(command, list);
}
for (const command of commands) {
  command.aliases = (aliasesByCommand.get(command.name) ?? []).sort();
}

writeFileSync(resolve(outDir, 'commandCatalog.json'), JSON.stringify(commands, null, 2) + '\n');
writeFileSync(resolve(outDir, 'featureMenu.json'), JSON.stringify(features, null, 2) + '\n');
console.log(`[sync] commands=${commands.length} features=${features.length} aliases=${aliasMap.size}`);
