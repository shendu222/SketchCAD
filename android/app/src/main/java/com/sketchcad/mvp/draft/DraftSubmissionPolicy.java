package com.sketchcad.mvp.draft;

/**
 * 草稿提交策略：绝不自动写入正式图纸。
 * 冲突时只提示并保留草稿，由用户选择刷新或重试。
 */
public final class DraftSubmissionPolicy {
    public enum Decision { ALLOW, CONFLICT, STALE, EMPTY }

    public static Decision evaluate(DraftRecord draft, long serverRevision, boolean userConfirmed) {
        if (draft == null || draft.content == null || draft.content.trim().isEmpty()) {
            return Decision.EMPTY;
        }
        if (serverRevision > draft.baseRevision) {
            return Decision.CONFLICT;
        }
        if (serverRevision < draft.baseRevision) {
            return Decision.STALE;
        }
        // 版本一致时仍需用户显式确认，不自动提交。
        return userConfirmed ? Decision.ALLOW : Decision.CONFLICT;
    }

    /** 用户选择“基于最新服务端版本重试”时，用当前 revision 生成新的待确认提交基准。 */
    public static DraftRecord rebase(DraftRecord draft, long serverRevision) {
        if (draft == null) return null;
        return new DraftRecord(draft.draftId, draft.drawingId, serverRevision,
                draft.content, System.currentTimeMillis(), "local", "rebased");
    }
}
