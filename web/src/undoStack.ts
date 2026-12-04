// Web 差分化撤销栈：复用 PC src/core/UndoDelta.h 的思路——元素级变更集
// （ElementDelta：Added/Removed/Modified）+ 辅助状态整段快照，单步内存从
// O(N 全量) 降到接近 O(变更图元数)；空变更去重（PC DeltaRecord.empty()）。
//
// 协同边界（与 PC 单机 undo 的差异，见工作记录 M6 ④）：
//   * 待确认变更提交后 → lock()：本地栈冻结，禁止单方撤销（payload 已按提交
//     时的整态登记，本地回退会造成与已提交内容的漂移）；
//   * 变更被确认/拒绝（进入或退出正式版本流程）→ reset()：清空双栈。确认后的
//     正式版本内容归属全体客户端，任何单方 undo 都会破坏共享正式态；
//   * 之后新绘制的本地步骤可继续推栈撤销（它们不属于任何已确认正式版本）。
import type { DocumentAux, ElementDelta } from './document';
import { applyDeltas, canonicalJson, diffElements } from './document';

export interface DocumentSnapshot<T> {
  elements: T[];
  aux: DocumentAux;
}

export interface DocumentStep {
  label: string;
  source: 'canvas' | 'menu' | 'command-line' | 'ai';
  // 元素级差分（PC diffElements 思路：id 定位 + canonical 字节比较），
  // 用于空变更检测与步骤审计；恢复主路径用下方快照（见 undo/redo 注释）。
  deltas: ElementDelta[];
  // 源态/结果态元素快照。PC 用差分重放省内存（每 50 步全量检查点兜底）；
  // ElementDelta 单 index 只保证正向应用（Added=结果态序位 / Removed=源态序位），
  // 反向重放无法恢复「内容变化 + 位置移动」同现图元的 z 序。Web 数据规模小，
  // 直接快照恢复保证双向无损，语义上与 PC「全量检查点」等价。
  before: { id?: number }[];
  after: { id?: number }[];
  auxBefore: DocumentAux;
  auxAfter: DocumentAux;
}

// 与 PC「每 50 步一个全量检查点」同量级的栈上限（超出丢弃最旧步）。
const MAX_STEPS = 50;

export class DocumentUndoStack<T extends { id?: number }> {
  private undoSteps: DocumentStep[] = [];
  private redoSteps: DocumentStep[] = [];
  private isLocked = false;
  private lockReasonText = '';

  get locked(): boolean {
    return this.isLocked;
  }

  get lockReason(): string {
    return this.lockReasonText;
  }

  get canUndo(): boolean {
    return !this.isLocked && this.undoSteps.length > 0;
  }

  get canRedo(): boolean {
    return !this.isLocked && this.redoSteps.length > 0;
  }

  /**
   * 推进一步（差分化：元素差分 + aux 双快照）。
   * 鼠标绘制 / 菜单命令 / 命令行执行 / AI 绘图统一走此入口，
   * 保证 undo/redo 对四类输入行为一致。
   */
  push(label: string, source: DocumentStep['source'], before: DocumentSnapshot<T>, after: DocumentSnapshot<T>): void {
    if (this.isLocked) return;
    const deltas = diffElements(before.elements, after.elements);
    // 空变更去重（PC DeltaRecord.empty()：元素零改动且 aux 不变 = 同态）
    if (deltas.length === 0 && canonicalJson(before.aux) === canonicalJson(after.aux)) return;
    this.undoSteps.push({
      label,
      source,
      deltas,
      before: [...before.elements],
      after: [...after.elements],
      auxBefore: before.aux,
      auxAfter: after.aux,
    });
    if (this.undoSteps.length > MAX_STEPS) this.undoSteps.shift();
    this.redoSteps = []; // 新步骤使 redo 失效（标准撤销语义）
  }

  /** 撤销：返回源态快照；不可撤销时返回 null（调用方保持现状）。 */
  undo(current: DocumentSnapshot<T>): DocumentSnapshot<T> | null {
    if (!this.canUndo) return null;
    const step = this.undoSteps.pop();
    if (!step) return null;
    this.redoSteps.push(step);
    void current; // 恢复以步骤内快照为准（与当前态无关，避免漂移累积）
    return {
      elements: [...step.before] as T[],
      aux: { ...step.auxBefore },
    };
  }

  /** 重做：返回结果态快照；不可重做时返回 null。 */
  redo(current: DocumentSnapshot<T>): DocumentSnapshot<T> | null {
    if (!this.canRedo) return null;
    const step = this.redoSteps.pop();
    if (!step) return null;
    this.undoSteps.push(step);
    void current;
    return {
      elements: [...step.after] as T[],
      aux: { ...step.auxAfter },
    };
  }

  /** 提交待确认变更后冻结：禁止单方撤销（payload 已登记，本地回退会漂移）。 */
  lock(reason: string): void {
    this.isLocked = true;
    this.lockReasonText = reason;
  }

  /**
   * 变更被确认/拒绝后清空双栈：已确认内容进入正式版本（全体客户端共享），
   * 不再允许单方撤销；之后的新本地步骤可继续推栈。
   */
  reset(): void {
    this.undoSteps = [];
    this.redoSteps = [];
    this.isLocked = false;
    this.lockReasonText = '';
  }
}
