package com.nestvm.host.scene.geometry;

import android.graphics.Rect;

import com.nestvm.host.scene.controller.ViewportController;
import com.nestvm.host.scene.model.SceneLayer;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.HashMap;
import java.util.Map;

/** The single coordinate, transform, z-order and clip calculation surface. */
public final class SceneGeometry {
    private final SceneStore store;
    private final ViewportController viewport;
    private int viewWidth;
    private int viewHeight;
    private long cacheToken = Long.MIN_VALUE;
    private final Map<Integer, float[]> originCache = new HashMap<>();
    private final Map<Integer, Float> alphaCache = new HashMap<>();
    private final Map<Integer, Long> zCache = new HashMap<>();
    private int drawerOverrideNodeId;
    private float drawerOverrideProgress = -1f;

    public SceneGeometry(SceneStore store, ViewportController viewport) {
        this.store = store;
        this.viewport = viewport;
    }

    public void setViewSize(int width, int height) {
        if (width == viewWidth && height == viewHeight) return;
        viewWidth = width;
        viewHeight = height;
        invalidate();
    }

    public int viewWidth() {
        return viewWidth;
    }

    public int viewHeight() {
        return viewHeight;
    }

    public void invalidate() {
        cacheToken = Long.MIN_VALUE;
    }

    /** Host-driven drawer presentation progress (0 closed .. 1 open). */
    public void setDrawerProgressOverride(int nodeId, float progress) {
        drawerOverrideNodeId = nodeId;
        drawerOverrideProgress = Math.max(0f, Math.min(1f, progress));
    }

    public void clearDrawerProgressOverride(int nodeId) {
        if (nodeId != 0 && nodeId != drawerOverrideNodeId) return;
        drawerOverrideNodeId = 0;
        drawerOverrideProgress = -1f;
    }

    public boolean hasDrawerProgressOverride(int nodeId) {
        return nodeId != 0 && nodeId == drawerOverrideNodeId
                && drawerOverrideProgress >= 0f;
    }

    public float drawerProgressOverride(int nodeId) {
        return hasDrawerProgressOverride(nodeId) ? drawerOverrideProgress : -1f;
    }

    /** Effective drawer progress including host-driven drag/settle overrides. */
    public float drawerProgress(SceneNode drawer) {
        if (drawer == null) return 0f;
        if (hasDrawerProgressOverride(drawer.objectId)) {
            return drawerOverrideProgress;
        }
        if (drawer.drawerProgress > 0f) return drawer.drawerProgress;
        return drawer.drawerOpen ? 1f : 0f;
    }

    private void ensureCache() {
        long token = ((long) store.generation() << 32)
                ^ (viewport.version() & 0xFFFFFFFFL);
        if (token == cacheToken) return;
        cacheToken = token;
        originCache.clear();
        alphaCache.clear();
        zCache.clear();
    }

    public float[] absoluteOrigin(SceneNode node) {
        if (node == null) return new float[] {0f, 0f};
        ensureCache();
        float[] cached = originCache.get(node.objectId);
        if (cached != null) return new float[] {cached[0], cached[1]};
        // Node bounds describe the laid-out box; matrix[2]/[5] carry the
        // guest's View.translationX/Y. The host must include that translation
        // in placement so animated/moved nodes (and their children) land where
        // the direct-line Android View would be.
        float x = node.bounds[0] + node.matrix[2];
        float y = node.bounds[1] + node.matrix[5];
        SceneNode parent = node.parentId == -1 ? null : store.node(node.parentId);
        if (parent != null) {
            float[] parentOrigin = absoluteOrigin(parent);
            x += parentOrigin[0];
            y += parentOrigin[1];
            if (parent.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                x -= viewport.offsetX(parent.objectId);
                y -= viewport.offsetY(parent.objectId);
            }
            if (node.semanticRole == SceneSemantics.SCENE_ROLE_DRAWER
                    && node.objectId == drawerOverrideNodeId
                    && drawerOverrideProgress >= 0f) {
                int nodeWidth = width(node);
                int parentWidth = width(parent);
                if (node.drawerSide == SceneSemantics.DRAWER_SIDE_END) {
                    x = parentOrigin[0] + parentWidth
                            - Math.round(nodeWidth * drawerOverrideProgress);
                } else {
                    x = parentOrigin[0] - nodeWidth
                            + Math.round(nodeWidth * drawerOverrideProgress);
                }
                y = parentOrigin[1];
            }
        }
        float[] stretched = applyOverscrollStretch(node, x, y);
        float[] result = {stretched[0], stretched[1]};
        originCache.put(node.objectId, result);
        return new float[] {x, y};
    }

    public float effectiveAlpha(SceneNode node) {
        if (node == null) return 0f;
        ensureCache();
        Float cached = alphaCache.get(node.objectId);
        if (cached != null) return cached;
        SceneLayer layer = store.index().layer(node.layerId);
        if (layer != null && !layer.visible) {
            alphaCache.put(node.objectId, 0f);
            return 0f;
        }
        float alpha = 1f;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if ((current.flags & SceneSemantics.FLAG_VISIBLE) == 0) {
                alphaCache.put(node.objectId, 0f);
                return 0f;
            }
            alpha *= Math.max(0f, Math.min(1f, current.alpha));
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        alphaCache.put(node.objectId, alpha);
        return alpha;
    }

    public boolean isEffectivelyVisible(SceneNode node) {
        if (node == null) return false;
        return effectiveAlpha(node) > 0f;
    }

    public long effectiveZ(SceneNode node) {
        if (node == null) return 0;
        ensureCache();
        Long cached = zCache.get(node.objectId);
        if (cached != null) return cached;
        long z = 0;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            z += Math.round((current.zOrder + current.elevation) * 1000f);
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        SceneLayer layer = store.index().layer(node.layerId);
        if (layer != null) z += (long) layer.zOrder * 1_000_000L;
        zCache.put(node.objectId, z);
        return z;
    }

    /** Ancestor clipping excluding scrollable viewports (handled separately). */
    public Rect ancestorClip(SceneNode node) {
        if (node == null || node.parentId == -1) return null;
        Rect result = null;
        SceneNode current = store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                if (current.parentId == -1) break;
                current = store.node(current.parentId);
                continue;
            }
            int w = current.bounds[2] - current.bounds[0];
            int h = current.bounds[3] - current.bounds[1];
            if (w > 0 && h > 0) {
                float[] origin = absoluteOrigin(current);
                Rect r = new Rect((int) origin[0], (int) origin[1],
                        (int) origin[0] + w, (int) origin[1] + h);
                if (result == null) {
                    result = r;
                } else if (!result.intersect(r)) {
                    result.setEmpty();
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return result;
    }

    /** Intersection of all scrollable ancestor viewports (fixed in root space). */
    public Rect scrollViewportClip(SceneNode node) {
        if (node == null || node.parentId == -1) return null;
        Rect result = null;
        SceneNode current = store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                int w = current.bounds[2] - current.bounds[0];
                int h = current.bounds[3] - current.bounds[1];
                if (w > 0 && h > 0) {
                    float[] origin = absoluteOrigin(current);
                    Rect r = new Rect((int) origin[0], (int) origin[1],
                            (int) origin[0] + w, (int) origin[1] + h);
                    if (result == null) {
                        result = r;
                    } else if (!result.intersect(r)) {
                        result.setEmpty();
                    }
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return result;
    }

    public boolean isInside(SceneNode node, SceneNode ancestor) {
        if (node == null || ancestor == null) return false;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.objectId == ancestor.objectId) return true;
            if (current.parentId == -1) return false;
            current = store.node(current.parentId);
        }
        return false;
    }

    public boolean containsPoint(SceneNode node, float x, float y) {
        if (node == null) return false;
        float[] origin = absoluteOrigin(node);
        int w = width(node);
        int h = height(node);
        return x >= origin[0] && x <= origin[0] + w
                && y >= origin[1] && y <= origin[1] + h;
    }

    public SceneNode nearestScrollableAncestor(SceneNode node, boolean vertical) {
        if (node == null) return null;
        SceneNode current = node;
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE
                    && (vertical ? current.scrollAxis == SceneSemantics.SCROLL_AXIS_VERTICAL
                            : current.scrollAxis == SceneSemantics.SCROLL_AXIS_HORIZONTAL)
                    && (vertical ? current.scrollRange[1] > 0
                            : current.scrollRange[0] > 0)) {
                return current;
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return null;
    }

    public int width(SceneNode node) {
        return Math.max(0, node.bounds[2] - node.bounds[0]);
    }

    public int height(SceneNode node) {
        return Math.max(0, node.bounds[3] - node.bounds[1]);
    }

    public int viewportOffsetX(SceneNode node) {
        return node == null ? 0 : viewport.offsetX(node.objectId);
    }

    public int viewportOffsetY(SceneNode node) {
        return node == null ? 0 : viewport.offsetY(node.objectId);
    }

    public float scaleX(SceneNode node) {
        return (float) Math.hypot(node.matrix[0], node.matrix[3]);
    }

    public float scaleY(SceneNode node) {
        return (float) Math.hypot(node.matrix[1], node.matrix[4]);
    }

    /** Android 12+ stretch overscroll scale inherited from scroll ancestors. */
    public float stretchScaleX(SceneNode node) {
        float scale = 1f;
        SceneNode current = node == null || node.parentId == -1
                ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                float over = viewport.overscrollX(current.objectId);
                if (over != 0f) {
                    scale *= 1f + stretchFraction(over, Math.max(1, width(current)));
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return scale;
    }

    public float stretchScaleY(SceneNode node) {
        float scale = 1f;
        SceneNode current = node == null || node.parentId == -1
                ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                float over = viewport.overscrollY(current.objectId);
                if (over != 0f) {
                    scale *= 1f + stretchFraction(over, Math.max(1, height(current)));
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return scale;
    }

    private static float stretchFraction(float overscroll, int viewportSize) {
        return Math.min(0.08f, Math.abs(overscroll) / Math.max(1f, viewportSize) * 0.05f);
    }

    private float[] applyOverscrollStretch(SceneNode node, float x, float y) {
        if (node == null || node.parentId == -1) return new float[] {x, y};
        SceneNode current = store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (current.semanticRole == SceneSemantics.SCENE_ROLE_SCROLLABLE) {
                float overX = viewport.overscrollX(current.objectId);
                float overY = viewport.overscrollY(current.objectId);
                if (overX != 0f || overY != 0f) {
                    float[] base = absoluteOrigin(current);
                    int vw = Math.max(1, width(current));
                    int vh = Math.max(1, height(current));
                    if (overX != 0f) {
                        float sx = 1f + stretchFraction(overX, vw);
                        float anchorX = overX < 0f ? base[0] : base[0] + vw;
                        x = anchorX + (x - anchorX) * sx;
                    }
                    if (overY != 0f) {
                        float sy = 1f + stretchFraction(overY, vh);
                        float anchorY = overY < 0f ? base[1] : base[1] + vh;
                        y = anchorY + (y - anchorY) * sy;
                    }
                }
            }
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return new float[] {x, y};
    }

    public float rotationDegrees(SceneNode node) {
        return (float) Math.toDegrees(Math.atan2(node.matrix[3], node.matrix[0]));
    }
}
