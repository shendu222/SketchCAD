package com.sketchcad.mvp.model;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** 待确认图层及其来源标识，语义与 Web/桌面端一致。 */
public final class PendingLayer {
    public final String layerId;
    public final String ownerUserId;
    public final String ownerClientId;
    public final String displayName;
    public final String color;
    public final String lineStyle;
    public final List<String> changeIds;

    public PendingLayer(String layerId, String ownerUserId, String ownerClientId,
                        String displayName, String color, String lineStyle, List<String> changeIds) {
        this.layerId = layerId;
        this.ownerUserId = ownerUserId;
        this.ownerClientId = ownerClientId;
        this.displayName = displayName;
        this.color = color;
        this.lineStyle = lineStyle;
        this.changeIds = changeIds;
    }

    public static List<PendingLayer> fromChanges(JSONObject response) {
        List<PendingLayer> result = new ArrayList<>();
        if (response == null) return result;
        JSONArray changes = response.optJSONArray("changes");
        if (changes == null) return result;
        for (int i = 0; i < changes.length(); i++) {
            JSONObject change = changes.optJSONObject(i);
            if (change == null) continue;
            String clientId = change.optString("clientId", "");
            String layerId = change.optString("layerId", "layer-" + clientId);
            String userId = change.optString("authorUserId", "");
            result.add(new PendingLayer(
                    layerId,
                    userId,
                    clientId,
                    "待确认-" + clientId,
                    colorFor(clientId),
                    "dash",
                    new ArrayList<>(java.util.Collections.singletonList(
                            change.optString("changeId", "")))
            ));
        }
        return result;
    }

    private static String colorFor(String clientId) {
        int hash = clientId == null ? 0 : clientId.hashCode();
        int r = 80 + Math.abs(hash % 100);
        int g = 80 + Math.abs((hash / 7) % 100);
        int b = 80 + Math.abs((hash / 13) % 100);
        return String.format("#%02X%02X%02X", r, g, b);
    }
}
