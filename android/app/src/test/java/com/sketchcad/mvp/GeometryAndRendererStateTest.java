package com.sketchcad.mvp;

import com.sketchcad.mvp.model.Geometry;
import com.sketchcad.mvp.model.PendingLayer;
import com.sketchcad.mvp.render.CadRenderer;

import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import static org.junit.Assert.*;

/** OpenGL ES 真机渲染不可用时，用渲染状态测试补充缩放/平移/选择/图层逻辑覆盖。 */
public class GeometryAndRendererStateTest {
    @Test
    public void geometryKeepsServerSchemaAndCoordinates() {
        String json = "{\"schemaVersion\":1,\"engine\":\"server\",\"deterministic\":true," +
                "\"elements\":[{\"type\":\"line\",\"specification\":\"M10X100\"," +
                "\"x1\":0,\"y1\":0,\"x2\":10,\"y2\":5,\"layerId\":\"layer-1\"}]}";
        Geometry geometry = Geometry.from(json);
        assertTrue(geometry.matchesServerSchema());
        assertEquals(1, geometry.elements.size());
        assertEquals("line", geometry.elements.get(0).type);
        assertEquals(10f, geometry.elements.get(0).x2, 0.001f);
        assertEquals("layer-1", geometry.elements.get(0).layerId);
    }

    @Test
    public void rendererTracksScalePanAndSelection() {
        String json = "{\"schemaVersion\":1,\"engine\":\"server\",\"deterministic\":true," +
                "\"elements\":[{\"type\":\"line\",\"x1\":0,\"y1\":0,\"x2\":10,\"y2\":0}]}";
        CadRenderer renderer = new CadRenderer();
        renderer.setGeometry(Geometry.from(json));
        assertEquals(1, renderer.formalLineCount());

        float before = renderer.scale();
        renderer.zoom(1.5f, 0f, 0f);
        assertTrue(renderer.scale() > before);
        renderer.pan(0.5f, -0.5f);
        assertEquals(0.5f, renderer.offsetX(), 0.001f);
        assertEquals(-0.5f, renderer.offsetY(), 0.001f);

        renderer.resetView();
        assertEquals(1f, renderer.scale(), 0.001f);
        assertEquals(-1, renderer.pick(5f, 5f));
    }

    @Test
    public void pendingLayersCarryOwnerIdentity() throws Exception {
        org.json.JSONObject response = new org.json.JSONObject();
        org.json.JSONArray changes = new org.json.JSONArray();
        changes.put(new org.json.JSONObject()
                .put("changeId", "change-1")
                .put("clientId", "client-web-a")
                .put("layerId", "layer-web-a"));
        response.put("changes", changes);
        List<PendingLayer> layers = PendingLayer.fromChanges(response);
        assertEquals(1, layers.size());
        assertEquals("client-web-a", layers.get(0).ownerClientId);
        assertEquals("change-1", layers.get(0).changeIds.get(0));
        assertTrue(layers.get(0).displayName.contains("client-web-a"));
    }
}
