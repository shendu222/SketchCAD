package com.sketchcad.mvp.model;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** 消费服务端统一几何 JSON（schemaVersion=1），不在本地复制几何算法。 */
public final class Geometry {
    public static final class Element {
        public final String type;
        public final String specification;
        public final float x1;
        public final float y1;
        public final float x2;
        public final float y2;
        public final String layerId;

        public Element(String type, String specification, float x1, float y1,
                       float x2, float y2, String layerId) {
            this.type = type;
            this.specification = specification;
            this.x1 = x1;
            this.y1 = y1;
            this.x2 = x2;
            this.y2 = y2;
            this.layerId = layerId;
        }
    }

    public final int schemaVersion;
    public final String engine;
    public final boolean deterministic;
    public final List<Element> elements;

    private Geometry(int schemaVersion, String engine, boolean deterministic,
                     List<Element> elements) {
        this.schemaVersion = schemaVersion;
        this.engine = engine;
        this.deterministic = deterministic;
        this.elements = elements;
    }

    public static Geometry from(String json) {
        try {
            JSONObject root = new JSONObject(json == null ? "{}" : json);
            int schema = root.optInt("schemaVersion", 0);
            String engine = root.optString("engine", "");
            boolean deterministic = root.optBoolean("deterministic", false);
            List<Element> parsed = new ArrayList<>();
            JSONArray array = root.optJSONArray("elements");
            if (array != null) {
                for (int i = 0; i < array.length(); i++) {
                    JSONObject item = array.optJSONObject(i);
                    if (item == null) continue;
                    String type = item.optString("type", "unknown");
                    String spec = item.optString("specification", "");
                    String layerId = item.optString("layerId", "");
                    float[] line = readLine(item);
                    parsed.add(new Element(type, spec, line[0], line[1], line[2], line[3], layerId));
                }
            }
            return new Geometry(schema, engine, deterministic, parsed);
        } catch (Exception e) {
            return new Geometry(0, "", false, new ArrayList<Element>());
        }
    }

    private static float[] readLine(JSONObject item) {
        JSONArray points = item.optJSONArray("points");
        if (points != null && points.length() >= 2) {
            JSONObject a = points.optJSONObject(0);
            JSONObject b = points.optJSONObject(1);
            if (a != null && b != null) {
                return new float[]{
                        (float) a.optDouble("x", 0), (float) a.optDouble("y", 0),
                        (float) b.optDouble("x", 0), (float) b.optDouble("y", 0)
                };
            }
        }
        if (item.has("x1")) {
            return new float[]{
                    (float) item.optDouble("x1", 0), (float) item.optDouble("y1", 0),
                    (float) item.optDouble("x2", 0), (float) item.optDouble("y2", 0)
            };
        }
        float radius = (float) item.optDouble("radius", 1);
        return new float[]{-radius, 0, radius, 0};
    }

    public boolean matchesServerSchema() { return schemaVersion == 1 && deterministic; }
}
