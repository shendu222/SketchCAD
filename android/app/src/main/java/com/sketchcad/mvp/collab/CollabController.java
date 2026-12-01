package com.sketchcad.mvp.collab;

import com.sketchcad.mvp.api.ApiClient;
import com.sketchcad.mvp.api.ApiException;
import com.sketchcad.mvp.model.PendingLayer;

import org.json.JSONObject;

import java.util.List;

/** 协同会话适配层：加入共享图纸、查看待确认图层、主客户端确认/拒绝/移交与导出。 */
public final class CollabController {
    private final ApiClient api;
    private String sessionId;
    private String drawingId;
    private String clientId;
    private String userId;

    public CollabController(ApiClient api) {
        this.api = api;
    }

    public void configure(String sessionId, String drawingId, String clientId, String userId) {
        this.sessionId = sessionId;
        this.drawingId = drawingId;
        this.clientId = clientId;
        this.userId = userId;
    }

    public JSONObject joinSession() throws ApiException {
        JSONObject existing = null;
        try {
            existing = api.getSession(sessionId);
        } catch (ApiException e) {
            if (e.kind() != ApiException.Kind.NOT_FOUND &&
                    e.httpStatus() != 404 && e.businessCode() != 5) throw e;
        }
        if (existing != null) return existing;
        return api.createSession(sessionId, drawingId, clientId, userId);
    }

    public JSONObject session() throws ApiException {
        return api.getSession(sessionId);
    }

    public List<PendingLayer> pendingLayers() throws ApiException {
        return PendingLayer.fromChanges(api.listPendingChanges(sessionId));
    }

    public JSONObject confirm(String changeId) throws ApiException {
        return api.confirmChange(sessionId, changeId, clientId);
    }

    public JSONObject reject(String changeId) throws ApiException {
        return api.rejectChange(sessionId, changeId, clientId);
    }

    public JSONObject transfer(String newClientId, String newUserId) throws ApiException {
        return api.transferMainClient(sessionId, newClientId, newUserId);
    }

    public JSONObject export(long revision, String destination) throws ApiException {
        return api.exportVersion(sessionId, drawingId, revision, destination);
    }

    public boolean isMainClient() {
        try {
            JSONObject current = session();
            return clientId.equals(current.optString("mainClientId", ""));
        } catch (Exception e) {
            return false;
        }
    }

    public String sessionId() { return sessionId; }
    public String drawingId() { return drawingId; }
    public String clientId() { return clientId; }
    public String userId() { return userId; }
}
