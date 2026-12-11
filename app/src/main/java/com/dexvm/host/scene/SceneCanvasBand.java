package com.dexvm.host.scene;

import android.content.Context;
import android.graphics.Canvas;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/** One generic Canvas layer between platform-surface proxies. */
final class SceneCanvasBand extends View {
    private final GuestSceneView scene;
    private final SceneCanvasRenderer renderer;
    private final List<Integer> nodeIds = new ArrayList<>();

    SceneCanvasBand(Context context, GuestSceneView scene,
                    SceneCanvasRenderer renderer) {
        super(context);
        this.scene = scene;
        this.renderer = renderer;
        setWillNotDraw(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }

    void setNodes(List<Integer> ids) {
        if (nodeIds.equals(ids)) return;
        nodeIds.clear();
        nodeIds.addAll(ids);
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        for (Integer id : nodeIds) {
            SceneDecoder.Node node = scene.node(id);
            if (node != null && scene.shouldDrawNode(node)) {
                renderer.draw(canvas, node);
            }
        }
    }
}
