package com.sketchcad.mvp.render;

import android.opengl.GLES20;
import android.opengl.GLSurfaceView;

import com.sketchcad.mvp.model.Geometry;
import com.sketchcad.mvp.model.PendingLayer;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.util.ArrayList;
import java.util.List;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * 基于 OpenGL ES 2.0 的图纸预览渲染器。
 * 只消费服务端统一几何 JSON；待确认图层用独立颜色与偏移显示来源。
 */
public final class CadRenderer implements GLSurfaceView.Renderer {
    private static final String VERTEX_SHADER =
            "attribute vec2 aPosition;" +
            "uniform vec2 uOffset;" +
            "uniform float uScale;" +
            "void main() {" +
            "  gl_Position = vec4(aPosition * uScale + uOffset, 0.0, 1.0);" +
            "}";
    private static final String FRAGMENT_SHADER =
            "precision mediump float;" +
            "uniform vec4 uColor;" +
            "void main() { gl_FragColor = uColor; }";

    private int program;
    private int positionHandle;
    private int offsetHandle;
    private int scaleHandle;
    private int colorHandle;

    private final List<float[]> formalLines = new ArrayList<>();
    private final List<float[]> pendingLines = new ArrayList<>();
    private final List<String> pendingOwners = new ArrayList<>();

    private float scale = 1.0f;
    private float offsetX = 0.0f;
    private float offsetY = 0.0f;
    private float bounds = 10.0f;
    private int lastSelected = -1;

    private volatile boolean geometryDirty = true;
    private volatile boolean pendingDirty = true;

    public void setGeometry(Geometry geometry) {
        formalLines.clear();
        if (geometry != null) {
            for (Geometry.Element element : geometry.elements) {
                formalLines.add(new float[]{element.x1, element.y1, element.x2, element.y2});
            }
        }
        recomputeBounds();
        geometryDirty = true;
    }

    public void setPendingLayers(List<PendingLayer> layers) {
        pendingLines.clear();
        pendingOwners.clear();
        if (layers != null) {
            for (PendingLayer layer : layers) {
                pendingOwners.add(layer.ownerClientId);
                // 待确认图层以轻微偏移显示，避免与正式图元完全重叠导致来源不可辨。
                float shift = 0.2f * (pendingOwners.size() % 3 + 1);
                pendingLines.add(new float[]{
                        shift, shift, shift + 1.2f, shift + 0.8f
                });
            }
        }
        pendingDirty = true;
    }

    public void zoom(float factor, float focusX, float focusY) {
        float old = scale;
        scale = Math.max(0.15f, Math.min(12.0f, scale * factor));
        // 保持焦点世界坐标不变。
        offsetX = focusX - (focusX - offsetX) * (scale / old);
        offsetY = focusY - (focusY - offsetY) * (scale / old);
    }

    public void pan(float dx, float dy) {
        offsetX += dx;
        offsetY += dy;
    }

    public void resetView() {
        scale = 1.0f;
        offsetX = 0.0f;
        offsetY = 0.0f;
    }

    /** 屏幕坐标 [-1,1] 命中检测，返回被选中的正式图元索引。 */
    public int pick(float ndcX, float ndcY) {
        float worldX = (ndcX - offsetX) / scale;
        float worldY = (ndcY - offsetY) / scale;
        float threshold = 0.35f / Math.max(scale, 0.001f);
        int best = -1;
        float bestDistance = Float.MAX_VALUE;
        for (int i = 0; i < formalLines.size(); i++) {
            float[] line = formalLines.get(i);
            float distance = distanceToSegment(worldX, worldY, line);
            if (distance < threshold && distance < bestDistance) {
                best = i;
                bestDistance = distance;
            }
        }
        lastSelected = best;
        return best;
    }

    public int selectedIndex() { return lastSelected; }
    public float scale() { return scale; }
    public float offsetX() { return offsetX; }
    public float offsetY() { return offsetY; }
    public int formalLineCount() { return formalLines.size(); }
    public int pendingLineCount() { return pendingLines.size(); }
    public List<String> pendingOwners() { return new ArrayList<>(pendingOwners); }

    @Override
    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        GLES20.glClearColor(0.96f, 0.96f, 0.94f, 1.0f);
        GLES20.glEnable(GLES20.GL_BLEND);
        GLES20.glBlendFunc(GLES20.GL_SRC_ALPHA, GLES20.GL_ONE_MINUS_SRC_ALPHA);
        program = createProgram(VERTEX_SHADER, FRAGMENT_SHADER);
        positionHandle = GLES20.glGetAttribLocation(program, "aPosition");
        offsetHandle = GLES20.glGetUniformLocation(program, "uOffset");
        scaleHandle = GLES20.glGetUniformLocation(program, "uScale");
        colorHandle = GLES20.glGetUniformLocation(program, "uColor");
    }

    @Override
    public void onSurfaceChanged(GL10 gl, int width, int height) {
        GLES20.glViewport(0, 0, width, height);
    }

    @Override
    public void onDrawFrame(GL10 gl) {
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
        if (program == 0) return;
        GLES20.glUseProgram(program);
        GLES20.glUniform2f(offsetHandle, offsetX, offsetY);
        GLES20.glUniform1f(scaleHandle, scale / Math.max(bounds, 1.0f));

        drawLines(formalLines, new float[]{0.12f, 0.16f, 0.22f, 1.0f});
        drawLines(pendingLines, new float[]{0.90f, 0.32f, 0.18f, 0.85f});

        if (lastSelected >= 0 && lastSelected < formalLines.size()) {
            List<float[]> selection = new ArrayList<>();
            selection.add(formalLines.get(lastSelected));
            drawLines(selection, new float[]{0.10f, 0.55f, 0.95f, 1.0f});
        }
        geometryDirty = false;
        pendingDirty = false;
    }

    private void drawLines(List<float[]> lines, float[] color) {
        if (lines.isEmpty()) return;
        FloatBuffer buffer = ByteBuffer.allocateDirect(lines.size() * 4 * 2 * 4)
                .order(ByteOrder.nativeOrder()).asFloatBuffer();
        for (float[] line : lines) {
            buffer.put(line[0]).put(line[1]);
            buffer.put(line[2]).put(line[3]);
        }
        buffer.position(0);
        GLES20.glVertexAttribPointer(positionHandle, 2, GLES20.GL_FLOAT, false, 0, buffer);
        GLES20.glEnableVertexAttribArray(positionHandle);
        GLES20.glUniform4fv(colorHandle, 1, color, 0);
        GLES20.glDrawArrays(GLES20.GL_LINES, 0, lines.size() * 2);
        GLES20.glDisableVertexAttribArray(positionHandle);
    }

    private void recomputeBounds() {
        float max = 1.0f;
        for (float[] line : formalLines) {
            max = Math.max(max, Math.abs(line[0]));
            max = Math.max(max, Math.abs(line[1]));
            max = Math.max(max, Math.abs(line[2]));
            max = Math.max(max, Math.abs(line[3]));
        }
        bounds = max;
    }

    private static float distanceToSegment(float px, float py, float[] line) {
        float ax = line[0], ay = line[1], bx = line[2], by = line[3];
        float dx = bx - ax, dy = by - ay;
        float length2 = dx * dx + dy * dy;
        if (length2 < 1e-6f) return (float) Math.hypot(px - ax, py - ay);
        float t = ((px - ax) * dx + (py - ay) * dy) / length2;
        t = Math.max(0f, Math.min(1f, t));
        return (float) Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
    }

    private static int createProgram(String vertexSource, String fragmentSource) {
        int vertex = compile(GLES20.GL_VERTEX_SHADER, vertexSource);
        int fragment = compile(GLES20.GL_FRAGMENT_SHADER, fragmentSource);
        if (vertex == 0 || fragment == 0) return 0;
        int result = GLES20.glCreateProgram();
        GLES20.glAttachShader(result, vertex);
        GLES20.glAttachShader(result, fragment);
        GLES20.glLinkProgram(result);
        int[] linked = new int[1];
        GLES20.glGetProgramiv(result, GLES20.GL_LINK_STATUS, linked, 0);
        if (linked[0] == 0) {
            GLES20.glDeleteProgram(result);
            return 0;
        }
        return result;
    }

    private static int compile(int type, String source) {
        int shader = GLES20.glCreateShader(type);
        GLES20.glShaderSource(shader, source);
        GLES20.glCompileShader(shader);
        int[] compiled = new int[1];
        GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, compiled, 0);
        if (compiled[0] == 0) {
            GLES20.glDeleteShader(shader);
            return 0;
        }
        return shader;
    }
}
