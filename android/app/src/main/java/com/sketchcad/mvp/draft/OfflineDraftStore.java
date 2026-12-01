package com.sketchcad.mvp.draft;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * 离线草稿与正式版本缓存。仅写入 App 私有目录；
 * 草稿永不自动提交，联网后必须由用户显式确认再走服务端命令执行。
 */
public final class OfflineDraftStore {
    private static final String DRAFT_DIR = "drafts";
    private static final String CACHE_DIR = "cache";
    private static final String SUFFIX = ".json";
    private final Context context;

    public OfflineDraftStore(Context context) {
        this.context = context.getApplicationContext();
    }

    public void saveDraft(String draftId, String content) throws Exception {
        File dir = new File(context.getFilesDir(), DRAFT_DIR);
        if (!dir.exists() && !dir.mkdirs()) throw new Exception("cannot create draft directory");
        write(new File(dir, safe(draftId) + SUFFIX), content);
    }

    public String loadDraft(String draftId) {
        File file = new File(new File(context.getFilesDir(), DRAFT_DIR), safe(draftId) + SUFFIX);
        return file.exists() ? read(file) : "";
    }

    public List<String> listDrafts() {
        List<String> result = new ArrayList<>();
        File dir = new File(context.getFilesDir(), DRAFT_DIR);
        File[] files = dir.listFiles();
        if (files == null) return result;
        for (File file : files) {
            if (file.isFile() && file.getName().endsWith(SUFFIX)) {
                result.add(file.getName().substring(0, file.getName().length() - SUFFIX.length()));
            }
        }
        return result;
    }

    /** P9-08：保存带版本基准的草稿记录（JSON），仅本地，不触发任何服务端写入。 */
    public void saveDraftRecord(DraftRecord record) throws Exception {
        org.json.JSONObject json = new org.json.JSONObject();
        json.put("draftId", record.draftId);
        json.put("drawingId", record.drawingId);
        json.put("baseRevision", record.baseRevision);
        json.put("content", record.content);
        json.put("savedAtMs", record.savedAtMs);
        json.put("status", record.status);
        json.put("lastError", record.lastError);
        saveDraft(record.draftId, json.toString());
    }

    /** 读取草稿记录；不存在或格式错误返回 null，不自动提交。 */
    public DraftRecord loadDraftRecord(String draftId) {
        String raw = loadDraft(draftId);
        if (raw == null || raw.trim().isEmpty()) return null;
        try {
            org.json.JSONObject json = new org.json.JSONObject(raw);
            return new DraftRecord(
                    json.optString("draftId", draftId),
                    json.optString("drawingId", "drawing-1"),
                    json.optLong("baseRevision", 0),
                    json.optString("content", ""),
                    json.optLong("savedAtMs", 0),
                    json.optString("status", "local"),
                    json.optString("lastError", "")
            );
        } catch (Exception e) {
            return null;
        }
    }

    public void deleteDraft(String draftId) {
        File file = new File(new File(context.getFilesDir(), DRAFT_DIR), safe(draftId) + SUFFIX);
        if (file.exists()) file.delete();
    }

    /** 服务端正式版本只读缓存，不参与正式图纸写入。 */
    public void cacheFormalVersion(String drawingId, long revision, String geometryJson) throws Exception {
        File dir = new File(context.getFilesDir(), CACHE_DIR);
        if (!dir.exists() && !dir.mkdirs()) throw new Exception("cannot create cache directory");
        String name = safe(drawingId) + "-" + revision + SUFFIX;
        write(new File(dir, name), geometryJson);
    }

    public String loadCachedVersion(String drawingId, long revision) {
        File file = new File(new File(context.getFilesDir(), CACHE_DIR),
                safe(drawingId) + "-" + revision + SUFFIX);
        return file.exists() ? read(file) : "";
    }

    public File exportDirectory() {
        File dir = new File(context.getFilesDir(), "exports");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    private static void write(File file, String content) throws Exception {
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(content.getBytes(StandardCharsets.UTF_8));
        }
    }

    private static String read(File file) {
        try {
            int size = (int) file.length();
            byte[] buffer = new byte[Math.max(size, 0)];
            java.io.FileInputStream in = new java.io.FileInputStream(file);
            int offset = 0;
            while (offset < size) {
                int read = in.read(buffer, offset, size - offset);
                if (read < 0) break;
                offset += read;
            }
            in.close();
            return new String(buffer, 0, offset, StandardCharsets.UTF_8);
        } catch (Exception e) {
            return "";
        }
    }

    private static String safe(String value) {
        return value == null ? "draft" : value.replaceAll("[^A-Za-z0-9_.-]", "_");
    }
}
