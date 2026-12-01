#!/usr/bin/env node
// 单一数据源同步脚本：从 PC 端数据源生成 Web 端数据文件，禁止在 Web 手工维护第二份菜单/命令清单。
//   - config/command_catalog.json   → web/src/data/commandCatalog.json（命令：name/zhName/category/summary/shortcut）
//   - src/core/FeatureMenu.cpp      → web/src/data/featureMenu.json（功能：id/group/title/tip）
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
writeFileSync(resolve(outDir, 'commandCatalog.json'), JSON.stringify(commands, null, 2) + '\n');
writeFileSync(resolve(outDir, 'featureMenu.json'), JSON.stringify(features, null, 2) + '\n');
console.log(`[sync] commands=${commands.length} features=${features.length}`);
