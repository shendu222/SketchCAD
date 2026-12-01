package com.sketchcad.mvp.draft;

/** 草稿记录：携带基准 revision，提交前必须重新校验服务端版本。 */
public final class DraftRecord {
    public final String draftId;
    public final String drawingId;
    public final long baseRevision;
    public final String content;
    public final long savedAtMs;
    public final String status; // local / conflict / submitted
    public final String lastError;

    public DraftRecord(String draftId, String drawingId, long baseRevision, String content,
                       long savedAtMs, String status, String lastError) {
        this.draftId = draftId;
        this.drawingId = drawingId;
        this.baseRevision = baseRevision;
        this.content = content;
        this.savedAtMs = savedAtMs;
        this.status = status;
        this.lastError = lastError;
    }

    public static DraftRecord create(String draftId, String drawingId, long baseRevision, String content) {
        return new DraftRecord(draftId, drawingId, baseRevision, content,
                System.currentTimeMillis(), "local", "");
    }

    public DraftRecord withStatus(String newStatus, String error) {
        return new DraftRecord(draftId, drawingId, baseRevision, content,
                savedAtMs, newStatus, error);
    }
}
