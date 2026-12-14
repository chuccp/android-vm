package com.dexvm.host.scene.paint;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.SystemClock;
import android.view.View;
import android.widget.FrameLayout;

import com.dexvm.host.scene.adapter.HostViewBinder;
import com.dexvm.host.scene.controller.EditorController;
import com.dexvm.host.scene.controller.OverlayController;
import com.dexvm.host.scene.controller.SurfaceController;
import com.dexvm.host.scene.controller.ViewportController;
import com.dexvm.host.scene.diagnostics.SceneDiagnostics;
import com.dexvm.host.scene.geometry.SceneClipResolver;
import com.dexvm.host.scene.geometry.SceneGeometry;
import com.dexvm.host.scene.model.SceneLayer;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneResource;
import com.dexvm.host.scene.model.SceneStore;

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

        RenderItem(int nodeId, int renderPath, View proxy, long z, int order) {
            this.nodeId = nodeId;
            this.renderPath = renderPath;
            this.proxy = proxy;
            this.z = z;
            this.order = order;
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
        items.sort((left, right) -> {
            int byZ = Long.compare(left.z, right.z);
            if (byZ != 0) return byZ;
            int byOrder = Integer.compare(left.order, right.order);
            return byOrder != 0 ? byOrder
                    : Integer.compare(left.renderPath, right.renderPath);
        });
        List<Object> sequence = new ArrayList<>();
        List<Integer> canvas = new ArrayList<>();
        for (RenderItem item : items) {
            if (item.proxy == null) {
                canvas.add(item.nodeId);
                continue;
            }
            if (!canvas.isEmpty()) {
                sequence.add(new ArrayList<>(canvas));
                canvas.clear();
            }
            sequence.add(item.proxy);
        }
        if (!canvas.isEmpty()) sequence.add(new ArrayList<>(canvas));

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
        SceneLayer top = overlay.activeOverlayLayer();
        if (top != null) {
            float[] card = overlay.dialogCardRect(store.node(top.rootId));
            if (card != null) {
                paint.setStyle(Paint.Style.FILL);
                paint.setColor(Color.WHITE);
                canvas.drawRoundRect(card[0], card[1], card[2], card[3],
                        28f, 28f, paint);
            }
        }
        for (SceneNode node : store.frame().nodes) {
            if (!geometry.isEffectivelyVisible(node)) continue;
            if (node.backgroundResourceId != 0
                    || Color.alpha(node.backgroundColor) != 0) {
                renderer.drawNodeBackground(canvas, node);
            }
        }
        for (SceneLayer layer : store.frame().layers) {
            if (layer.dimAlpha <= 0f) continue;
            int alpha = Math.max(0, Math.min(255,
                    Math.round(layer.dimAlpha * 255f)));
            canvas.drawColor(Color.argb(alpha,
                    Color.red(layer.dimColor),
                    Color.green(layer.dimColor),
                    Color.blue(layer.dimColor)));
        }
    }

    public void drawOverlay(Canvas canvas) {
        if (store.frame() == null) return;
        List<SceneNode> nodes = store.frame().nodes;
        SceneNode drawer = overlay.openDrawerNode();
        if (drawer != null) {
            int edge = overlay.drawerEdgePx();
            if (edge > 0 && edge < host.getWidth()) {
                float progress = drawer.drawerProgress > 0f
                        ? Math.min(1f, drawer.drawerProgress) : 1f;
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
        drawDialogLayers(canvas);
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

    private void drawDialogLayers(Canvas canvas) {
        if (store.frame() == null) return;
        paint.setStyle(Paint.Style.FILL);
        for (SceneLayer layer : store.frame().layers) {
            if (layer.dimAlpha <= 0f) continue;
            int alpha = Math.max(0, Math.min(255,
                    Math.round(layer.dimAlpha * 255f)));
            paint.setColor(Color.argb(alpha,
                    Color.red(layer.dimColor),
                    Color.green(layer.dimColor),
                    Color.blue(layer.dimColor)));
            float left = 0f, top = 0f;
            float right = host.getWidth();
            float bottom = host.getHeight();
            float[] card = overlay.dialogCardRect(store.node(layer.rootId));
            if (card == null) {
                canvas.drawRect(left, top, right, bottom, paint);
                continue;
            }
            canvas.drawRect(0f, 0f, host.getWidth(), card[1], paint);
            canvas.drawRect(0f, card[3], host.getWidth(), host.getHeight(), paint);
            canvas.drawRect(0f, card[1], card[0], card[3], paint);
            canvas.drawRect(card[2], card[1], host.getWidth(), card[3], paint);
        }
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
