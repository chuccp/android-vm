package com.dexvm.host.scene.paint;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.View;

import com.dexvm.host.scene.geometry.SceneClipResolver;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneStore;

import java.util.ArrayList;
import java.util.List;

/** One generic Canvas band between host-view proxies in RenderItem order. */
final class SceneCanvasBand extends View {
    private final SceneStore store;
    private final SceneClipResolver clips;
    private final SceneCanvasRenderer renderer;
    private final List<Integer> nodeIds = new ArrayList<>();

    SceneCanvasBand(Context context, SceneStore store, SceneClipResolver clips,
                    SceneCanvasRenderer renderer) {
        super(context);
        this.store = store;
        this.clips = clips;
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
            SceneNode node = store.node(id);
            if (node == null || !node.isCanvasPath()) continue;
            Rect ancestor = clips.ancestorClip(node);
            Rect viewport = clips.viewportClip(node);
            RectF hole = clips.overlayHole(node);
            int drawerEdge = clips.drawerClipEdge(node);
            boolean drawerClip = drawerEdge > 0;
            if (ancestor == null && viewport == null && hole == null && !drawerClip) {
                renderer.draw(canvas, node);
                continue;
            }
            int save = canvas.save();
            if (ancestor != null) canvas.clipRect(ancestor);
            if (viewport != null) canvas.clipRect(viewport);
            if (drawerClip) {
                if (clips.drawerIsEnd()) {
                    canvas.clipRect(0, 0, drawerEdge, getHeight());
                } else {
                    canvas.clipRect(drawerEdge, 0, getWidth(), getHeight());
                }
            }
            if (hole != null) canvas.clipOutRect(hole);
            renderer.draw(canvas, node);
            canvas.restoreToCount(save);
        }
    }
}
