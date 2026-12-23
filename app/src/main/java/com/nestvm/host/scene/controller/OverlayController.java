package com.nestvm.host.scene.controller;

import android.graphics.RectF;

import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneFrame;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.List;

/** Drawer, modal, popup and overlay focus semantics. */
public final class OverlayController {
    private final SceneStore store;
    private final SceneGeometry geometry;
    private SceneFrame cachedFrame;
    private SceneLayer cachedOverlay;
    private SceneLayer cachedModal;
    private SceneNode cachedDrawer;
    private SceneNode cachedDrawerSurface;
    private int cachedDrawerHostId;
    private boolean cached;

    public OverlayController(SceneStore store, SceneGeometry geometry) {
        this.store = store;
        this.geometry = geometry;
    }

    private void ensureCache() {
        SceneFrame frame = store.frame();
        if (cached && cachedFrame == frame) return;
        cachedFrame = frame;
        cached = true;
        cachedOverlay = null;
        cachedModal = null;
        cachedDrawer = null;
        cachedDrawerSurface = null;
        cachedDrawerHostId = 0;
        if (frame == null) return;
        List<SceneLayer> layers = store.index().layers();
        for (SceneLayer layer : layers) {
            if (!layer.visible) continue;
            if (layer.kind == SceneSemantics.LAYER_POPUP
                    || layer.kind == SceneSemantics.LAYER_DIALOG
                    || layer.kind == SceneSemantics.LAYER_SYSTEM_OVERLAY) {
                cachedOverlay = layer;
            }
            if (layer.modal) cachedModal = layer;
        }
        for (SceneNode node
                : store.index().nodesWithRole(SceneSemantics.SCENE_ROLE_DRAWER)) {
            if (cachedDrawerHostId == 0) {
                cachedDrawerHostId = node.parentId == -1
                        ? node.objectId : node.parentId;
            }
            if (cachedDrawerSurface == null && node.bounds[2] > 0) {
                cachedDrawerSurface = node;
            }
            if (!geometry.isEffectivelyVisible(node)) continue;
            if ((node.drawerOpen || node.drawerProgress > 0f)
                    && node.bounds[2] > 0) {
                cachedDrawer = node;
                break;
            }
        }
    }

    public SceneLayer activeOverlayLayer() {
        ensureCache();
        return cachedOverlay;
    }

    public SceneLayer activeModalLayer() {
        ensureCache();
        return cachedModal;
    }

    public SceneLayer inputScopeLayer() {
        SceneLayer modal = activeModalLayer();
        return modal != null ? modal : activeOverlayLayer();
    }

    public int focusLayerId(SceneLayer layer) {
        if (layer == null) return 0;
        return layer.focusScope != 0 ? layer.focusScope : layer.layerId;
    }

    public SceneLayer activeDialogLayer() {
        return activeOverlayLayer();
    }

    public SceneNode overrideRoot(SceneLayer layer) {
        return layer == null ? null : store.node(layer.rootId);
    }

    public float[] dialogCardRect(SceneNode root) {
        if (root == null) return null;
        int w = root.bounds[2] - root.bounds[0];
        int h = root.bounds[3] - root.bounds[1];
        if (w <= 0 || h <= 0) return null;
        float[] origin = geometry.absoluteOrigin(root);
        return new float[] {origin[0] - 2f, origin[1] - 2f,
                origin[0] + w + 2f, origin[1] + h + 2f};
    }

    public float[] dialogCardRectForLayer(SceneLayer layer) {
        if (layer == null) return null;
        return dialogCardRect(store.node(layer.rootId));
    }

    public RectF dialogHoleFor(SceneNode node) {
        SceneLayer layer = activeOverlayLayer();
        if (layer == null || node == null || node.layerId == layer.layerId) return null;
        float[] card = dialogCardRect(store.node(layer.rootId));
        if (card == null) return null;
        float[] origin = geometry.absoluteOrigin(node);
        float left = origin[0];
        float top = origin[1];
        float right = left + (node.bounds[2] - node.bounds[0]);
        float bottom = top + (node.bounds[3] - node.bounds[1]);
        if (right <= card[0] || left >= card[2]
                || bottom <= card[1] || top >= card[3]) {
            return null;
        }
        return new RectF(card[0], card[1], card[2], card[3]);
    }

    public boolean coveredByDialog(SceneNode node) {
        SceneLayer layer = activeOverlayLayer();
        if (layer == null || node == null || node.layerId == layer.layerId) {
            return false;
        }
        float[] card = dialogCardRect(store.node(layer.rootId));
        if (card == null) return false;
        float[] origin = geometry.absoluteOrigin(node);
        float left = origin[0];
        float top = origin[1];
        float right = left + (node.bounds[2] - node.bounds[0]);
        float bottom = top + (node.bounds[3] - node.bounds[1]);
        return right > card[0] && left < card[2]
                && bottom > card[1] && top < card[3];
    }

    public SceneNode openDrawerNode() {
        ensureCache();
        if (cachedDrawer != null) return cachedDrawer;
        if (cachedDrawerSurface != null
                && geometry.hasDrawerProgressOverride(cachedDrawerSurface.objectId)
                && geometry.drawerProgressOverride(cachedDrawerSurface.objectId) > 0.0001f) {
            return cachedDrawerSurface;
        }
        return null;
    }

    /** Drawer view node even while fully closed (for host-driven edge drag). */
    public SceneNode drawerSurfaceNode() {
        ensureCache();
        return cachedDrawerSurface;
    }

    public int drawerEdgePx() {
        SceneNode drawer = openDrawerNode();
        if (drawer == null) return 0;
        float[] origin = geometry.absoluteOrigin(drawer);
        float edge = drawer.drawerSide == SceneSemantics.DRAWER_SIDE_END
                ? origin[0]
                : origin[0] + (drawer.bounds[2] - drawer.bounds[0]);
        return Math.max(0, Math.min(geometryWidth(), Math.round(edge)));
    }

    public boolean drawerIsEnd() {
        SceneNode drawer = openDrawerNode();
        return drawer != null && drawer.drawerSide == SceneSemantics.DRAWER_SIDE_END;
    }

    public int drawerObjectId() {
        ensureCache();
        return cachedDrawerHostId;
    }

    public boolean isInsideDrawer(SceneNode node) {
        SceneNode drawer = openDrawerNode();
        return drawer != null && node != null
                && geometry.isInside(node, drawer);
    }

    public SceneNode drawerHeaderNode(SceneNode drawer) {
        if (drawer == null) return null;
        SceneFrame frame = store.frame();
        if (frame == null) return null;
        int limit = frame.viewportHeight / 3;
        for (SceneNode node : store.children(drawer.objectId)) {
            if (!geometry.isEffectivelyVisible(node)) continue;
            int height = node.bounds[3] - node.bounds[1];
            if (node.bounds[1] == 0 && height > 0 && height < limit) return node;
        }
        return null;
    }

    public int drawerSide() {
        SceneNode drawer = openDrawerNode();
        return drawer == null ? 0 : drawer.drawerSide;
    }

    private int geometryWidth() {
        if (geometry.viewWidth() > 0) return geometry.viewWidth();
        SceneFrame frame = store.frame();
        if (frame != null) return frame.viewportWidth;
        return geometry.viewWidth();
    }
}
