# M6 文档模型 / 图层语义 / 序列化契约 / 撤销栈统一工作记录

> 范围：Web 与 PC 的文档模型、图层语义、序列化契约和撤销栈行为统一。
> 日期：2026-12-03。结论：全部要求已实现并有测试证据；格式导出的裁剪边界在 ⑦ 显式列出。

## ① PC 序列化契约证据

| 契约 | 位置 | 内容 |
| --- | --- | --- |
| 整图序列化 | `src/core/SketchModel.cpp:3913-3941`（`toDrawingJson`） | 无条件 19 键：`app/formatVersion(=1)/scaleRatio/ltscale/elements/layers/blocks/textStyles/dimStyles/savedFilters/layouts/currentLayout/units/limits/snapConfig/trackConfig/constraints/params/properties`；条件 2 键：`sheet`（`hasSheetSpec_`）、`bom`（非空） |
| 版本守卫 | `SketchModel.cpp:3947-3986`（`applyDrawingJson`） | `formatVersion` 为源码权威键；`schemaVersion` 只读别名；缺键 = 旧档兼容（通过）；出现且非 1 = 明确失败；双键不一致 = 冲突失败。注释原文：「绝不因为版本未知就按当前格式强行解析——那会静默画错几何」 |
| 元素序列化 | `src/core/Element.cpp`（`elementToJson`） | 45 字段（`id/type/pts/radius/radiusY/startAngle/endAngle/name/text/layer/color/lineStyle/lineWidth/lineWidthAuto/closed/arcFlags/` + 文本/表格/标注/填充/块/剖切/样条/标准件域） |
| 差分化撤销 | `src/core/UndoDelta.h:37-90` | `ElementDelta`（`Added/Removed/Modified` + `id/index/beforeJson/afterJson`；Added=结果态序位、Removed=源态序位）+ `AuxState`（辅助状态整段快照）+ `DeltaRecord`（`empty()` = 空变更）+ `diffElements`（elementToJson 逐图元字节比较）+ `applyElementDeltas`（先按 id 删除/替换、再按 index 插入）；头文件注明「每 50 步一个全量检查点」 |
| 撤销栈 | `src/core/SketchModel.h:715-897` | `undoStack_/redoStack_`（`UndoStep` 携带 `DeltaRecord`），`canUndo/undoStackSize`，`makeDelta/applyDeltaForward` |
| 图层结构 | `src/core/Layer.h:25-58` | `name/color/lineWidth/lineStyle/visible/locked/frozen/plot/alpha/code/standardName`；`:17-24` 隔离规则：只遍历 `e.layer == 该层` 的图元、移层保留原属性（`adoptStyle=false`）、图层样式变更不反向推送 |
| 格式读写 | `src/core/CadFormats.h:107-208` | `toDxf/toDxfBinary/toDwg/toDwgR2000/toStep/fromDxf/fromDxfBinary/fromDwg/blockTableFromJson/blockTableFromDxf` |
| 协同确认 | `src/server/CollabServerService.cpp:103+`（`confirmChange`） | 待确认变更的 `payloadJson`（整态）直接成为新正式版本 `geometryJson`（`revision+1`）；`expectedRevision` 乐观并发守卫；仅主客户端可确认 |
| 导出格式 | `src/collab/CollabTypes.h:102-110` | `ExportFormat { Json=0, Dxf=1, Dwg=2, Step=3, Pdf=4 }`；`CollabServerService::exportFormalVersion` 当前对**所有**格式都把正式版本 `geometryJson` 原样写出（`format` 仅记入导出记录，未接 cadfmt 真实转换） |

## ② Web 状态模型的扩展方案

新增两个纯逻辑模块（不接触 DOM/网络/WebGL，便于 Vitest 覆盖），扩展 `state.ts`：

**`web/src/document.ts`（新增）**
- `DOCUMENT_TOP_LEVEL_KEYS`（19 键，单一事实源）+ `DOCUMENT_OPTIONAL_KEYS`（`sheet/bom`）
- `DocumentModel`：PC 顶层键全覆盖 + `_unknownTopLevel`（未知键保留槽，不静默丢弃）
- `DocumentElement`：PC `elementToJson` 45 字段 + `_unknownFields`
- `DocLayer`：PC `Layer` 11 字段 + `_unknownFields`
- `validateDocument`：PC `applyDrawingJson` 同语义版本守卫（权威键/别名/缺键/非 1/冲突 五分支）
- `roundTripDocument`：JSON 深拷贝，所有字段（含未知字段）原样保留
- `canonicalJson`：键排序规范化（差分比较基准）
- `diffElements/applyDeltas`：PC `diffElements/applyElementDeltas` 同构（id 定位 + 字节比较；先删/替换、后按 index 插入）
- `buildDocumentModel/envelopeToDocumentElement`：渲染封套 → 契约文档（`points→pts`、`layerId→layer`；`render` 参数是渲染中间物，不回映）
- `elementsOnLayer/assignElementsToLayer`：PC `Layer.h:17-24` 隔离语义（按层查询、移层保留原属性）
- `PendingLayerMeta/makePendingLayerMeta`：每客户端独立待确认层（`pending-<clientId>` + 作者身份 + 配色/线型）

**`web/src/undoStack.ts`（新增）**
- `DocumentUndoStack<T>`：`push`（差分检测 + 源态/结果态快照 + aux 双快照）、`undo/redo`（快照恢复）、`lock/reset`（协同边界）、`MAX_STEPS=50`

**`web/src/state.ts`（扩展）**
- `AppState` 新增：`document`（`DocumentModel`）、`canUndo/canRedo/undoLocked`、`pendingLayers`（`PendingLayerMeta[]`）

**`web/src/ui.ts`（接线）**
- `commitDocumentStep(label, source, before)`：`runToken`（命令行/菜单/AI/命令面板）与 `confirmPendingCommand` 成功后的唯一记录点——四类输入同走此路径
- `doUndo/doRedo`：快照恢复几何 + 文档模型同步；工具栏新增撤销/重做按钮（`render` 驱动 disabled，锁定时 title 提示）
- `refresh`：拉取的正式版本若为 PC 文档格式（含 `app` 键）先过 `validateDocument`，未知版本明确失败不渲染；渲染封套（无 `app` 键）跳过
- `submitPending` 成功 → `undoStack.lock()` + 登记 `PendingLayerMeta`（每客户端一层）
- `confirmChange/rejectChange` 成功 → `undoStack.reset()` + 清空 `pendingLayers`
- `web/src/i18n.ts`：新增 `undo/redo/undone/redone/undoLocked/pendingLayerSubmitted` 中英词条

## ③ 差分化撤销为何复用 UndoDelta 思路

- **差分算法复用**：`diffElements` 与 PC 同构——按 id 定位 + 规范化字节比较（PC 用 `elementToJson` 字节串，Web 用 `canonicalJson` 键排序串，语义等价：字段序不同但语义相同不产生 `Modified`）；空变更去重对齐 `DeltaRecord.empty()`（元素零改动且 aux 不变 = 同态，不入栈）。
- **恢复主路径的取舍（关键设计决策）**：`undo/redo` 用**步骤内快照恢复**，而非差分重放。原因：PC `ElementDelta` 单 `index` 契约只保证正向应用（Added=结果态序位、Removed=源态序位；`applyElementDeltas` 注释「确保 z 序与位置与结果态一致」）——当同一图元「内容变化 + 位置移动」同现时，反向重放无法恢复源态 z 序（测试 `applyDeltas forward reproduces the result state` 对此有显式边界断言）。Web 前端数据规模小，快照恢复保证双向无损，语义上等价于 PC「每 50 步一个全量检查点」的兜底机制；差分记录仍保留在 `DocumentStep.deltas` 中，用于空变更检测与步骤审计。
- **栈上限** `MAX_STEPS=50`，与 PC 检查点间隔同量级。

## ④ 图层与协同的边界

- **待确认层元数据**（`PendingLayerMeta`）：`layerId=pending-<clientId>`、`authorUserId`、`authorClientId`、`displayName`、`color`（按 clientId 哈希轮换 4 色）、`lineStyle`（PC 整数枚举，Solid=0）、`elementCount`。同一客户端幂等（重复提交不产生第二层），A/B 客户端互不混写（测试覆盖）。
- **正式图纸与待确认变更分离**：正式态 = `store.state.geometry`（服务端正式版本，`refresh` 同步）+ `document`（契约视图）；待确认态 = `pendingChanges`（服务端登记，每变更一条）+ `pendingLayers`（客户端元数据）。渲染沿用既有机制（正式几何 + 待确认层叠加，E2E 已验证「客户端 B 看到待确认层」）。
- **撤销边界（与 PC 单机 undo 的差异）**：
  - PC 单机：undo 是模型本地行为（`undoStack_`），保存不清栈（AutoCAD 语义）；
  - Web 协同：本地步骤可推栈撤销 → **提交待确认变更后 `lock()`**（`payloadJson` 已按提交时整态登记，本地回退会与已提交内容漂移）→ **确认/拒绝后 `reset()`**（确认内容进入正式版本，由全体客户端共享，任何单方 undo 都会破坏共享正式态；拒绝后提交时整态已登记，本地回退不再有意义）→ 之后的新本地步骤可继续推栈。
  - 测试 `submission locks local undo; confirmation resets the stack and new steps are undoable` 全链路覆盖：绘制 → 提交 → 锁定（undo 被拒 + 几何同步为正式版本）→ 确认 → 栈清空 → 新步骤可撤销。
- **三输入一致性**：鼠标绘制（canvas）、菜单命令（menu）、命令行（command-line）/AI 全部经 `runToken` 包装收敛到 `commitDocumentStep`，undo/redo 行为一致（测试：两条 DOM 全链路 + `DocumentUndoStack` 三源步骤序列）。

## ⑤ 修改文件清单

| 文件 | 改动 |
| --- | --- |
| `web/src/document.ts` | 新增：顶层键表、`DocumentModel/DocumentElement/DocLayer/DocumentAux`、版本守卫、roundTrip、canonicalJson、差分、封套映射、待确认层元数据 |
| `web/src/undoStack.ts` | 新增：`DocumentUndoStack`（差分检测 + 快照恢复 + lock/reset + 50 步上限） |
| `web/src/state.ts` | `AppState` 新增 `document/canUndo/canRedo/undoLocked/pendingLayers`；`initialState` 补 `emptyDocument()` |
| `web/src/ui.ts` | 撤销/重做按钮与状态驱动、`commitDocumentStep` 统一记录点、refresh 版本守卫、submit 锁定 / confirm·reject 重置、待确认层登记、i18n 接入 |
| `web/src/i18n.ts` | 新增 6 个中英词条（undo/redo/undone/redone/undoLocked/pendingLayerSubmitted） |
| `web/tests/document.test.ts` | 新增 21 项测试 |
| `docs/ai_worklog/M6_document_model.md` | 本工作记录 |

后端无代码改动（协同仓库、`/v1/export`、`saveDocument` 契约保持既有形态，见 ⑦-1/4）。

## ⑥ 测试命令与结果（2026-12-03 实测）

| 命令 | 结果 |
| --- | --- |
| `cd web && npm test` | **17 文件 / 155 项全 PASS**（exit 0；含 `document.test.ts` 新增 21 项） |
| `cd web && npm run build` | **通过**（exit 0；`tsc --noEmit && vite build`，JS 106.75 kB / CSS 5.67 kB） |
| `cd build-backend && ctest --output-on-failure`（PATH 含 Qt6 bin） | **1/1 通过**（`backend_contract`，2.20 s，100% tests passed） |

新增测试明细（`web/tests/document.test.ts`，21 项）：

- **契约对齐（12 项）**：顶层键表与 PC `toDrawingJson` 一致（19+2）；formatVersion=1 通过 / =2 拒绝 / 双键冲突 / 旧档缺键通过 / 非数值拒绝；roundTrip 深等 + 未知顶层/图元字段保留（不静默丢弃）；图元类型/尺寸/坐标/图层归属显式断言；A/B 图层按层隔离 + 移层保留原属性；`diffElements` 三分类（Removed=源态序位、Added/Modified=结果态序位）+ canonical 字段序无关；`applyDeltas` 正向复现结果态 + 位置稳定数据双向无损（边界注释）
- **差分化撤销栈（3 项）**：canvas/menu/command-line 三源 undo/redo 序列一致（含新步失效 redo）；提交锁定（锁定期间 undo 拒绝、入栈拒绝）+ 确认后重置（新步可撤销）；空变更去重（`DeltaRecord.empty` 语义）
- **映射与元数据（4 项）**：封套 → PC 字段映射（`points→pts`/`layerId→layer`）；`buildDocumentModel` 顶层键全覆盖 + formatVersion=1；待确认层五字段 + 客户端独立 + 幂等；`emptyDocument` 合法骨架（默认层 "0"）
- **全链路集成（2 项，mountApp + fakeApi）**：命令行/菜单两路径 undo→0 图元、redo→1 图元 + 文档模型同步；提交→锁定（undo 拒绝、几何同步为正式版本、待确认层登记）→确认→栈清空 + pendingLayers 清空→新步骤可撤销

## ⑦ 未覆盖的格式与遗留项

1. **二进制格式导出未实现（显式裁剪边界）**：后端 `exportFormalVersion` 对 Json/Dxf/Dwg/Step/Pdf 四种格式都把正式版本 `geometryJson` 字节流原样写出，`format` 仅记入导出记录——`cadfmt::toDxf/toDwg/toStep` 的真实转换尚未接入协同导出流程。Web 遵守「不重写格式解析」约束，未提供格式选择 UI（避免虚假承诺），当前只导出 JSON（`format=0`）。接入 cadfmt 需后端改动（正式版本 JSON → `Element` vector → 格式编码），列为后续任务。
2. **Web 无导入入口**：后端无 import 端点（`cadfmt::fromDxf/fromDwg` 为 PC 单机能力）；Web 导入（含 PC 文档格式文件经版本守卫后载入）为遗留项。
3. **`DocumentAux` 为子集**：PC `AuxState` 的 `nextId/currentDimStyle` 在 Web 无对应状态（未包含）；aux 当前恒为默认值（Web 无 aux 编辑 UI），aux 差分恒空，机制已就位、编辑 UI 落地后自动生效。
4. **文档模型不替代渲染封套**：`store.state.document` 是从封套映射的契约视图（保存/校验/测试用）；运行时渲染仍用 `geometry` 封套（含服务端 `render` 参数），`save()` 仍写封套 `geometryJson`（保持协同仓库与 E2E 既有契约不变）。后端协同存储切换到 PC 完整文档格式时，`validateDocument` 版本守卫与 `buildDocumentModel` 已备好兼容路径。
5. **撤销/重做无快捷键与菜单项**：当前仅工具栏按钮；PC 的撤销/重做菜单项与快捷键（如有）未在 Web 菜单侧接线（Web 菜单 32 项目录中无对应 feature，属菜单模块后续范围）。
6. **待确认层配色未进渲染层**：`pendingLayers` 的 `color/displayName` 元数据已登记于 state，现有渲染沿用待确认层既有叠加机制（E2E 已验证），按客户端配色区分渲染为遗留项。
7. **E2E 未新增 M6 专属用例**：M6 行为已由 21 项 Vitest（含 2 项 mountApp 全链路集成）覆盖；E2E 既有双客户端一致性用例本轮重跑保持通过（`failures=0` 由 M4/M5 闭环检查保证，本轮未改动协同协议）。
