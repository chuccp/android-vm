package com.nestvm.host.scene.paint;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.View;

import com.nestvm.host.scene.geometry.SceneClipResolver;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** One generic Canvas band between host-view proxies in RenderItem order. */
public final class SceneCanvasBand extends View {
    private final Rect clipScratchA = new Rect();
    private final Rect clipScratchB = new Rect();
    private final SceneStore store;
    private final SceneClipResolver clips;
    private final SceneCanvasRenderer renderer;
    private final List<Integer> nodeIds = new ArrayList<>();
    private final HashMap<Integer, Integer> overlaySaves = new HashMap<>();
    private final Rect clipped = new Rect();
    private final Rect drawerRect = new Rect();
    private final RectF clippedF = new RectF();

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

    /** 负数列标记：「-1」是宿主代理分隔（不在本列表），<= -2 表示 overlay 回放标记。 */
    static int overlayMarker(int nodeId) {
        return -(nodeId + 2);
    }

    static int overlayNodeId(int marker) {
        return -marker - 2;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        overlaySaves.clear();
        // 复用裁剪矩形：每个节点每次绘制不再分配 Rect。
        final Rect ancestorRect = clipScratchA;
        final Rect viewportRect = clipScratchB;
        for (Integer rawId : nodeIds) {
            if (rawId != null && rawId <= -2) {
                int nodeId = overlayNodeId(rawId);
                SceneNode overlayNode = store.node(nodeId);
                if (overlayNode != null && overlayNode.isCanvasPath()) {
                    renderer.drawOverlay(canvas, overlayNode);
                    renderer.drawForeground(canvas, overlayNode);
                }
                Integer restoreTo = overlaySaves.remove(nodeId);
                if (restoreTo != null) canvas.restoreToCount(restoreTo);
                continue;
            }
            if (rawId == null) continue;
            int id = rawId;
            SceneNode node = store.node(id);
            if (node == null || !node.isCanvasPath()) continue;
            boolean hasAncestor = clips.ancestorClip(node, ancestorRect);
            boolean hasViewport = clips.viewportClip(node, viewportRect);
            int drawerEdge = clips.drawerClipEdge(node);
            boolean drawerClip = drawerEdge > 0;
            clipped.set(0, 0, getWidth(), getHeight());
            boolean empty = hasAncestor && !clipped.intersect(ancestorRect)
                    || hasViewport && !clipped.intersect(viewportRect);
            if (!empty && drawerClip) {
                if (clips.drawerIsEnd()) {
                    drawerRect.set(0, 0, drawerEdge, getHeight());
                } else {
                    drawerRect.set(drawerEdge, 0, getWidth(), getHeight());
                }
                empty = !clipped.intersect(drawerRect);
            }
            if (empty) {
                if (SceneCanvasRenderer.DEBUG_TRACE && SceneCanvasRenderer.traceable(node)) {
                    android.util.Log.i("NestVmBgTrace", "skip-empty id=" + id
                            + " b=" + node.bounds[0] + "," + node.bounds[1] + ","
                            + node.bounds[2] + "," + node.bounds[3]
                            + " a=" + (hasAncestor ? ancestorRect.toShortString() : "-")
                            + " v=" + (hasViewport ? viewportRect.toShortString() : "-")
                            + " c=" + clipped.toShortString());
                }
                continue;
            }
            clippedF.set(clipped);
            if (!renderer.intersectsClip(node, clippedF)) {
                if (SceneCanvasRenderer.DEBUG_TRACE && SceneCanvasRenderer.traceable(node)) {
                    android.util.Log.i("NestVmBgTrace", "skip-clip id=" + id
                            + " b=" + node.bounds[0] + "," + node.bounds[1] + ","
                            + node.bounds[2] + "," + node.bounds[3]
                            + " a=" + (hasAncestor ? ancestorRect.toShortString() : "-")
                            + " v=" + (hasViewport ? viewportRect.toShortString() : "-")
                            + " c=" + clipped.toShortString());
                }
                continue;
            }
            boolean clipped = hasAncestor || hasViewport || drawerClip;
            int save = clipped ? canvas.save() : -1;
            if (clipped) {
                if (hasAncestor) canvas.clipRect(ancestorRect);
                if (hasViewport) canvas.clipRect(viewportRect);
                if (drawerClip) {
                    if (clips.drawerIsEnd()) {
                        canvas.clipRect(0, 0, drawerEdge, getHeight());
                    } else {
                        canvas.clipRect(drawerEdge, 0, getWidth(), getHeight());
                    }
                }
            }
            int layerSave = renderer.beginOverlayLayer(canvas, node);
            if (layerSave >= 0) {
                // 层与 clip save 都留到 overlay 标记处再 restore。
                overlaySaves.put(id, clipped ? save : layerSave);
                renderer.draw(canvas, node);
                continue;
            }
            renderer.draw(canvas, node);
            if (clipped) canvas.restoreToCount(save);
        }
        // 未闭合的 overlay 层（理论上不会发生）兜底还原。
        if (!overlaySaves.isEmpty()) {
            for (Integer restoreTo : overlaySaves.values()) {
                canvas.restoreToCount(restoreTo);
            }
            overlaySaves.clear();
        }
    }
}
