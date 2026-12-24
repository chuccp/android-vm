package com.nestvm.host.scene.geometry;

import android.graphics.Rect;
import android.graphics.RectF;

import com.nestvm.host.scene.controller.OverlayController;
import com.nestvm.host.scene.model.SceneNode;

/** Resolves ancestor clip, viewport clip, overlay holes and drawer clipping. */
public final class SceneClipResolver {
    private final SceneGeometry geometry;
    private final OverlayController overlay;

    public SceneClipResolver(SceneGeometry geometry, OverlayController overlay) {
        this.geometry = geometry;
        this.overlay = overlay;
    }

    public Rect ancestorClip(SceneNode node) {
        return geometry.ancestorClip(node);
    }

    public boolean ancestorClip(SceneNode node, Rect out) {
        return geometry.ancestorClip(node, out);
    }

    public Rect viewportClip(SceneNode node) {
        return geometry.scrollViewportClip(node);
    }

    public boolean viewportClip(SceneNode node, Rect out) {
        return geometry.scrollViewportClip(node, out);
    }

    public RectF overlayHole(SceneNode node) {
        return overlay.dialogHoleFor(node);
    }

    public int drawerClipEdge(SceneNode node) {
        int edge = overlay.drawerEdgePx();
        if (edge <= 0 || overlay.isInsideDrawer(node)) return 0;
        return edge;
    }

    public boolean drawerIsEnd() {
        return overlay.drawerIsEnd();
    }

    /** Combined ancestor + viewport clip in root coordinates. */
    public Rect combinedClip(SceneNode node) {
        Rect ancestor = geometry.ancestorClip(node);
        Rect viewport = geometry.scrollViewportClip(node);
        if (ancestor == null) return viewport == null ? null : new Rect(viewport);
        if (viewport == null) return new Rect(ancestor);
        Rect result = new Rect(ancestor);
        if (!result.intersect(viewport)) result.setEmpty();
        return result;
    }
}
