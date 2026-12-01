package com.sketchcad.mvp.render;

import android.content.Context;
import android.opengl.GLSurfaceView;
import android.util.AttributeSet;
import android.view.MotionEvent;

/** 触摸适配：单指平移、双指缩放、单击选择。 */
public final class CadGLSurfaceView extends GLSurfaceView {
    private final CadRenderer renderer;
    private float lastX;
    private float lastY;
    private float lastDistance;
    private boolean multiTouch = false;
    private OnSelectionListener selectionListener;

    public interface OnSelectionListener {
        void onSelected(int index);
    }

    public CadGLSurfaceView(Context context) {
        this(context, null);
    }

    public CadGLSurfaceView(Context context, AttributeSet attrs) {
        super(context, attrs);
        setEGLContextClientVersion(2);
        renderer = new CadRenderer();
        setRenderer(renderer);
        setRenderMode(GLSurfaceView.RENDERMODE_WHEN_DIRTY);
    }

    public void setOnSelectionListener(OnSelectionListener listener) {
        this.selectionListener = listener;
    }

    public CadRenderer renderer() { return renderer; }

    public void refresh() { requestRender(); }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
                lastX = event.getX(0);
                lastY = event.getY(0);
                multiTouch = false;
                return true;
            case MotionEvent.ACTION_POINTER_DOWN:
                if (event.getPointerCount() >= 2) {
                    lastDistance = distance(event);
                    multiTouch = true;
                }
                return true;
            case MotionEvent.ACTION_MOVE:
                if (event.getPointerCount() >= 2 && multiTouch) {
                    float current = distance(event);
                    float factor = current / Math.max(lastDistance, 1f);
                    float focusX = (event.getX(0) + event.getX(1)) / (2f * getWidth()) * 2f - 1f;
                    float focusY = 1f - (event.getY(0) + event.getY(1)) / (2f * getHeight()) * 2f;
                    renderer.zoom(factor, focusX, focusY);
                    lastDistance = current;
                    lastX = event.getX(0);
                    lastY = event.getY(0);
                } else {
                    float dx = (event.getX(0) - lastX) / getWidth() * 2f / Math.max(renderer.scale(), 0.01f);
                    float dy = (lastY - event.getY(0)) / getHeight() * 2f / Math.max(renderer.scale(), 0.01f);
                    renderer.pan(dx, dy);
                    lastX = event.getX(0);
                    lastY = event.getY(0);
                }
                requestRender();
                return true;
            case MotionEvent.ACTION_UP:
                if (!multiTouch && selectionListener != null) {
                    float ndcX = event.getX(0) / getWidth() * 2f - 1f;
                    float ndcY = 1f - event.getY(0) / getHeight() * 2f;
                    int index = renderer.pick(ndcX, ndcY);
                    selectionListener.onSelected(index);
                    requestRender();
                }
                multiTouch = false;
                return true;
            case MotionEvent.ACTION_POINTER_UP:
                multiTouch = false;
                lastDistance = 0f;
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private static float distance(MotionEvent event) {
        float dx = event.getX(0) - event.getX(1);
        float dy = event.getY(0) - event.getY(1);
        return (float) Math.hypot(dx, dy);
    }
}
