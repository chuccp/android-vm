package com.nestvm.host.scene.paint;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.SystemClock;
import android.view.View;
import android.widget.FrameLayout;

import com.nestvm.host.scene.adapter.HostViewBinder;
import com.nestvm.host.scene.controller.EditorController;
import com.nestvm.host.scene.controller.OverlayController;
import com.nestvm.host.scene.controller.SurfaceController;
import com.nestvm.host.scene.controller.ViewportController;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.geometry.SceneClipResolver;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneStore;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Map;

/**
 * Canvas render bands, backgrounds, overlays and shared RenderItem ordering.
 * It never creates Android widget views, mutates the Store or handles input.
 */
public final class ScenePainter {
    private static final class RenderItem {
        final int nodeId;
        final int renderPath;
        final View proxy;
        final long z;
        final int order;
        final boolean overlay;

        RenderItem(int nodeId, int renderPath, View proxy, long z, int order) {
            this(nodeId, renderPath, proxy, z, order, false);
        }

        RenderItem(int nodeId, int renderPath, View proxy, long z, int order,
                   boolean overlay) {
            this.nodeId = nodeId;
            this.renderPath = renderPath;
            this.proxy = proxy;
            this.z = z;
            this.order = order;
            this.overlay = overlay;
        }
    }

    private final Context context;
    private final FrameLayout host;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private final SceneClipResolver clips;
    private final OverlayController overlay;
    private final ViewportController viewport;
    private final HostViewBinder hostViews;
    private final SurfaceController surfaces;
    private final EditorController editor;
    private final SceneDiagnostics diagnostics;
    private final SceneCanvasRenderer renderer;
    private final Paint paint = new Paint();
    private final Paint drawerScrimPaint = new Paint();
    private final List<SceneCanvasBand> renderBands = new ArrayList<>();
    private final Map<Integer, SceneLayerDimView> dimViews = new java.util.HashMap<>();
    private final List<View> lastOrderedChildren = new ArrayList<>();
    private int renderBandCount;
    private int surfaceProxyCount;
    private boolean renderInterleaved;

    public ScenePainter(Context context, FrameLayout host, SceneStore store,
                        SceneGeometry geometry, SceneClipResolver clips,
                        OverlayController overlay, ViewportController viewport,
                        HostViewBinder hostViews, SurfaceController surfaces,
                        EditorController editor, SceneDiagnostics diagnostics) {
        this.context = context;
        this.host = host;
        this.store = store;
        this.geometry = geometry;
        this.clips = clips;
        this.overlay = overlay;
        this.viewport = viewport;
        this.hostViews = hostViews;
        this.surfaces = surfaces;
        this.editor = editor;
        this.diagnostics = diagnostics;
        this.renderer = new SceneCanvasRenderer(context, store, geometry, diagnostics);
        this.drawerScrimPaint.setColor(0x99000000);
    }

    public void setApkPath(String apkPath) {
        renderer.setApkPath(apkPath);
    }

    public void syncResources(Map<Integer, SceneResource> previous,
                              Map<Integer, SceneResource> current) {
        renderer.syncResources(previous, current);
    }

    public void rebuild() {
        if (store.frame() == null) {
            removeAllBands();
            removeAllDimViews();
            renderBandCount = 0;
            surfaceProxyCount = 0;
            renderInterleaved = false;
            return;
        }
        List<RenderItem> items = new ArrayList<>();
        Map<Integer, View> hostRoots = hostViews.rootViews();
        Map<Integer, View> surfaceViews = surfaces.views();
        List<SceneNode> nodes = store.frame().nodes;
        for (SceneNode node : nodes) {
            View proxy = null;
            if (node.isHostViewPath()) {
                proxy = hostRoots.get(node.objectId);
                if (proxy == null) continue;
            } else if (node.isPluginPath()) {
                proxy = surfaceViews.get(node.objectId);
                if (proxy == null) continue;
            }
            items.add(new RenderItem(node.objectId, node.renderPath, proxy,
                    geometry.effectiveZ(node),
                    store.index().treeOrder(node.objectId)));
        }
        for (SceneNode dbgNode : nodes) {
            float[] o = geometry.absoluteOrigin(dbgNode);
            int bw = Math.max(0, dbgNode.bounds[2] - dbgNode.bounds[0]);
            int bh = Math.max(0, dbgNode.bounds[3] - dbgNode.bounds[1]);
            if (o[0] < 230 && o[0] + bw > 70 && o[1] < 80 && o[1] + bh > 22) {
                View dbgProxy = dbgNode.isHostViewPath() ? hostViews.rootViews().get(dbgNode.objectId)
                        : dbgNode.isPluginPath() ? surfaces.views().get(dbgNode.objectId) : null;
                android.util.Log.i("NestVmDbg", "all node=" + dbgNode.objectId + " cls=" + dbgNode.className
                        + " path=" + dbgNode.renderPath + " o=" + o[0] + "," + o[1]
                        + " w=" + bw + " h=" + bh + " vis=" + dbgNode.isVisible()
                        + " text=" + dbgNode.text + " draw=" + dbgNode.drawResourceId
                        + " img=" + dbgNode.imageResourceId + " gimg=" + dbgNode.guestImageResource
                        + " fgD=" + dbgNode.foregroundDrawResourceId()
                        + (dbgProxy != null ? " proxyVis=" + dbgProxy.getVisibility()
                            + " px=" + dbgProxy.getX() + "," + dbgProxy.getY()
                            + " pw=" + dbgProxy.getWidth() + " ph=" + dbgProxy.getHeight() : ""));
            }
        }
        items.sort((left, right) -> {
            int byZ = Long.compare(left.z, right.z);
            if (byZ != 0) return byZ;
            int byOrder = Integer.compare(left.order, right.order);
            return byOrder != 0 ? byOrder
                    : Integer.compare(left.renderPath, right.renderPath);
        });
        // app-owned ViewGroup dispatchDraw overlay：AOSP 语义下 overlay 绘制发生在
        // 该节点子树之后；按树序把 overlay 标记插到子树最后一项之后，band 遇到
        // 标记时回放 overlay 并关闭节点开启的合成层。
        List<RenderItem> orderedItems = items;
        java.util.Set<Integer> overlayNodeIds = new java.util.HashSet<>();
        for (SceneNode node : nodes) {
            if (node.isCanvasPath() && (renderer.hasOverlayDraw(node)
                    || renderer.hasForeground(node))) {
                overlayNodeIds.add(node.objectId);
            }
        }
        if (!overlayNodeIds.isEmpty()) {
            Map<Integer, Integer> lastSubtreeIndex = new java.util.HashMap<>();
            for (int i = 0; i < items.size(); i++) {
                SceneNode cursor = store.node(items.get(i).nodeId);
                int guard = 0;
                while (cursor != null && guard++ < 512) {
                    if (overlayNodeIds.contains(cursor.objectId)) {
                        lastSubtreeIndex.put(cursor.objectId, i);
                    }
                    if (cursor.parentId <= 0) break;
                    cursor = store.node(cursor.parentId);
                }
            }
            Map<Integer, RenderItem> itemByNode = new java.util.HashMap<>();
            for (RenderItem item : items) itemByNode.put(item.nodeId, item);
            orderedItems = new ArrayList<>(items.size() + lastSubtreeIndex.size());
            for (int i = 0; i < items.size(); i++) {
                orderedItems.add(items.get(i));
                for (Map.Entry<Integer, Integer> entry : lastSubtreeIndex.entrySet()) {
                    if (entry.getValue() != i) continue;
                    RenderItem base = itemByNode.get(entry.getKey());
                    if (base == null) continue;
                    orderedItems.add(new RenderItem(base.nodeId, base.renderPath, null,
                            base.z, base.order, true));
                }
            }
        }
        // 窗口 dim：AOSP WindowManager 在弹层窗口之下、下层窗口之上绘制全屏 dim。
        // 按 layer 边界把 dim View 插入绘制序列：基座窗口保持可见（被压暗），
        // 弹层自身背景/文字不被压暗；弹层根透明时下层窗口按真实透明度透出。
        int minLayerZ = Integer.MAX_VALUE;
        for (SceneLayer layer : store.frame().layers) {
            if (!layer.visible) continue;
            if (layer.zOrder < minLayerZ) minLayerZ = layer.zOrder;
        }
        Map<Integer, SceneLayer> dimLayers = new java.util.HashMap<>();
        for (SceneLayer layer : store.frame().layers) {
            if (!layer.visible || layer.dimAlpha <= 0f) continue;
            if (layer.zOrder <= minLayerZ) continue;
            dimLayers.put(layer.layerId, layer);
        }
        java.util.Set<Integer> activeDimViews = new java.util.HashSet<>();
        List<Object> sequence = new ArrayList<>();
        List<Integer> canvas = new ArrayList<>();
        int lastLayerId = -1;
        for (RenderItem item : orderedItems) {
            SceneNode itemNode = store.node(item.nodeId);
            int layerId = itemNode == null ? 0 : itemNode.layerId;
            if (layerId != lastLayerId) {
                SceneLayer dimLayer = dimLayers.get(layerId);
                if (dimLayer != null && !activeDimViews.contains(layerId)) {
                    if (!canvas.isEmpty()) {
                        sequence.add(new ArrayList<>(canvas));
                        canvas.clear();
                    }
                    SceneLayerDimView dimView = dimViews.get(layerId);
                    if (dimView == null) {
                        dimView = new SceneLayerDimView(context);
                        dimViews.put(layerId, dimView);
                        host.addView(dimView, new FrameLayout.LayoutParams(
                                FrameLayout.LayoutParams.MATCH_PARENT,
                                FrameLayout.LayoutParams.MATCH_PARENT));
                    }
                    dimView.setDim(dimLayer.dimColor, dimLayer.dimAlpha);
                    activeDimViews.add(layerId);
                    sequence.add(dimView);
                }
                lastLayerId = layerId;
            }
            if (item.proxy == null) {
                canvas.add(item.overlay
                        ? SceneCanvasBand.overlayMarker(item.nodeId) : item.nodeId);
                continue;
            }
            if (!canvas.isEmpty()) {
                sequence.add(new ArrayList<>(canvas));
                canvas.clear();
            }
            sequence.add(item.proxy);
        }
        if (!canvas.isEmpty()) sequence.add(new ArrayList<>(canvas));
        java.util.List<Integer> staleDims = new ArrayList<>();
        for (Integer key : dimViews.keySet()) {
            if (!activeDimViews.contains(key)) staleDims.add(key);
        }
        for (Integer key : staleDims) {
            SceneLayerDimView stale = dimViews.remove(key);
            if (stale != null) host.removeView(stale);
        }

        int bandCount = 0;
        int proxyCount = 0;
        boolean sawBand = false;
        boolean sawProxy = false;
        boolean interleaved = false;
        for (Object item : sequence) {
            if (item instanceof List) {
                bandCount++;
                if (sawProxy) interleaved = true;
                sawBand = true;
            } else if (item instanceof SceneLayerDimView) {
                // dim 层不属于 widget proxy，也不计入 canvas band
            } else {
                proxyCount++;
                if (sawBand) interleaved = true;
                sawProxy = true;
            }
        }
        renderBandCount = bandCount;
        surfaceProxyCount = proxyCount;
        renderInterleaved = interleaved;
        while (renderBands.size() < bandCount) {
            SceneCanvasBand band = new SceneCanvasBand(context, store, clips, renderer);
            renderBands.add(band);
            host.addView(band, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        while (renderBands.size() > bandCount) {
            SceneCanvasBand band = renderBands.remove(renderBands.size() - 1);
            host.removeView(band);
        }
        int bandIndex = 0;
        for (Object item : sequence) {
            if (item instanceof List) {
                @SuppressWarnings("unchecked")
                List<Integer> ids = (List<Integer>) item;
                renderBands.get(bandIndex++).setNodes(ids);
            }
        }
        List<View> ordered = new ArrayList<>();
        bandIndex = 0;
        for (Object item : sequence) {
            ordered.add(item instanceof List ? renderBands.get(bandIndex++) : (View) item);
        }
        if (!ordered.equals(lastOrderedChildren)) {
            for (View child : ordered) child.bringToFront();
            lastOrderedChildren.clear();
            lastOrderedChildren.addAll(ordered);
        }
        diagnostics.recordBands(bandCount, proxyCount, interleaved);
    }

    public void removeAllBands() {
        for (SceneCanvasBand band : renderBands) host.removeView(band);
        renderBands.clear();
        lastOrderedChildren.clear();
    }

    private void removeAllDimViews() {
        for (SceneLayerDimView dim : dimViews.values()) host.removeView(dim);
        dimViews.clear();
    }

    public void invalidateBands(android.graphics.Rect damage) {
        if (damage == null) return;
        for (SceneCanvasBand band : renderBands) band.invalidate(damage);
        host.invalidate(damage);
    }

    public void invalidateAll() {
        for (SceneCanvasBand band : renderBands) band.invalidate();
        host.invalidate();
    }

    public int renderBandCount() {
        return renderBandCount;
    }

    public int surfaceProxyCount() {
        return surfaceProxyCount;
    }

    public boolean renderInterleaved() {
        return renderInterleaved;
    }

    public void close() {
        renderer.close();
    }

    public void clearCache() {
        renderer.clearCache();
    }

    public void drawUnderlay(Canvas canvas) {
        if (store.frame() == null) return;
        SceneNode drawer = overlay.openDrawerNode();
        if (drawer != null) {
            float[] origin = geometry.absoluteOrigin(drawer);
            paint.setColor(Color.WHITE);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawRect(origin[0], origin[1],
                    origin[0] + geometry.width(drawer),
                    origin[1] + geometry.height(drawer), paint);
            SceneNode header = overlay.drawerHeaderNode(drawer);
            if (header != null) {
                float[] headerOrigin = geometry.absoluteOrigin(header);
                paint.setColor(0xFF0E3B33);
                canvas.drawRect(headerOrigin[0], headerOrigin[1],
                        headerOrigin[0] + geometry.width(header),
                        headerOrigin[1] + geometry.height(header), paint);
            }
        }
        for (SceneNode node : store.frame().nodes) {
            if (!geometry.isEffectivelyVisible(node)) continue;
            if (node.backgroundResourceId != 0 || node.guestBackgroundResource != 0
                    || Color.alpha(node.backgroundColor) != 0) {
                renderer.drawNodeBackground(canvas, node);
            }
        }
        // dim 由按 layer 边界插入的 SceneLayerDimView 绘制：AOSP 中 dim 位于
        // 下层窗口内容之上、Dialog 窗口内容之下，不会压暗 Dialog 自身内容。
    }

    public void drawOverlay(Canvas canvas) {
        if (store.frame() == null) return;
        List<SceneNode> nodes = store.frame().nodes;
        SceneNode drawer = overlay.openDrawerNode();
        if (drawer != null) {
            int edge = overlay.drawerEdgePx();
            if (edge > 0 && edge < host.getWidth()) {
                float progress = Math.min(1f, geometry.drawerProgress(drawer));
                int alpha = Math.max(0, Math.min(255,
                        Math.round(drawer.drawerScrimAlpha * progress * 255f)));
                int color = (alpha << 24) | (drawer.drawerScrimColor & 0xFFFFFF);
                drawerScrimPaint.setColor(color);
                if (overlay.drawerIsEnd()) {
                    canvas.drawRect(0, 0, edge, host.getHeight(),
                            drawerScrimPaint);
                } else {
                    canvas.drawRect(edge, 0, host.getWidth(), host.getHeight(),
                            drawerScrimPaint);
                }
            }
        }
        drawAdapterErrors(canvas, nodes);
        long overscrollAt = viewport.transientOverscrollAt();
        if (overscrollAt == 0) return;
        long elapsed = SystemClock.uptimeMillis() - overscrollAt;
        if (elapsed >= 220) {
            viewport.clearTransientOverscroll();
            return;
        }
        renderer.drawOverscrollGlow(canvas, host.getWidth(), host.getHeight(),
                viewport.transientOverscrollX(), viewport.transientOverscrollY(),
                1f - elapsed / 220f);
        host.postInvalidateOnAnimation();
    }

    private void drawAdapterErrors(Canvas canvas, List<SceneNode> nodes) {
        for (SceneNode node : nodes) {
            if (node.adapterError == null) continue;
            if (!geometry.isEffectivelyVisible(node)) continue;
            int width = geometry.width(node);
            int height = geometry.height(node);
            if (width <= 0 || height <= 0) continue;
            float[] origin = geometry.absoluteOrigin(node);
            int save = canvas.save();
            canvas.translate(origin[0], origin[1]);
            float rotation = geometry.rotationDegrees(node);
            if (rotation != 0f) canvas.rotate(rotation);
            float scaleX = geometry.scaleX(node);
            float scaleY = geometry.scaleY(node);
            if (scaleX != 1f || scaleY != 1f) canvas.scale(scaleX, scaleY);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0x33D32F2F);
            canvas.drawRect(0, 0, width, height, paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(2f);
            paint.setColor(0xFFD32F2F);
            canvas.drawRect(1, 1, width - 1, height - 1, paint);
            canvas.restoreToCount(save);
        }
        paint.setStyle(Paint.Style.FILL);
    }
}
