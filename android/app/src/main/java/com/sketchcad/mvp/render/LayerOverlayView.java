package com.sketchcad.mvp.render;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.View;

import com.sketchcad.mvp.model.PendingLayer;

import java.util.ArrayList;
import java.util.List;

/** 在 OpenGL 画布上叠加待确认图层来源标识，规则与 WebGL 图层高亮一致。 */
public final class LayerOverlayView extends View {
    private final List<PendingLayer> layers = new ArrayList<>();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    public LayerOverlayView(Context context) { this(context, null); }

    public LayerOverlayView(Context context, AttributeSet attrs) {
        super(context, attrs);
        paint.setTextSize(28f);
        paint.setColor(Color.rgb(20, 24, 30));
    }

    public void setLayers(List<PendingLayer> newLayers) {
        layers.clear();
        if (newLayers != null) layers.addAll(newLayers);
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        int x = 16;
        int y = 40;
        for (PendingLayer layer : layers) {
            paint.setColor(parseColor(layer.color));
            canvas.drawCircle(x + 10, y - 8, 10f, paint);
            paint.setColor(Color.rgb(20, 24, 30));
            canvas.drawText("待确认 " + layer.ownerClientId + " / " + layer.layerId, x + 28, y, paint);
            y += 38;
        }
        if (!layers.isEmpty()) {
            paint.setColor(Color.rgb(90, 96, 104));
            canvas.drawText("缩放/平移后可查看来源图层", x, y + 8, paint);
        }
    }

    private static int parseColor(String color) {
        try {
            return Color.parseColor(color);
        } catch (Exception e) {
            return Color.rgb(230, 80, 50);
        }
    }
}
