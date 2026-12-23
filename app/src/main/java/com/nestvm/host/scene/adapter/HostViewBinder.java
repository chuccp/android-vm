package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.widget.FrameLayout;

import com.nestvm.host.scene.controller.EditorController;
import com.nestvm.host.scene.controller.OverlayController;
import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.geometry.SceneClipResolver;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/** Owns HOST_VIEW adapter bindings, host attachment, geometry and lifecycle. */
public final class HostViewBinder {
    private static final class Entry {
        final HostWidgetAdapter adapter;
        final ViewBinding binding;
        Entry(HostWidgetAdapter adapter, ViewBinding binding) {
            this.adapter = adapter;
            this.binding = binding;
        }
    }

    private final FrameLayout host;
    private final Context widgetContext;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private final SceneClipResolver clipResolver;
    private final OverlayController overlay;
    private final EditorController editor;
    private final HostWidgetAdapterRegistry registry;
    private final SceneDiagnostics diagnostics;
    private final Map<Integer, Entry> entries = new LinkedHashMap<>();
    private final Map<Integer, View> rootViews = new HashMap<>();

    public HostViewBinder(FrameLayout host, Context widgetContext, SceneStore store,
                          SceneGeometry geometry, SceneClipResolver clipResolver,
                          OverlayController overlay, EditorController editor,
                          HostWidgetAdapterRegistry registry,
                          SceneDiagnostics diagnostics) {
        this.host = host;
        this.widgetContext = widgetContext;
        this.store = store;
        this.geometry = geometry;
        this.clipResolver = clipResolver;
        this.overlay = overlay;
        this.editor = editor;
        this.registry = registry;
        this.diagnostics = diagnostics;
    }

    public Map<Integer, View> rootViews() {
        return rootViews;
    }

    public View viewFor(int objectId) {
        Entry entry = entries.get(objectId);
        return entry == null ? null : entry.binding.view;
    }

    public boolean hasBinding(int objectId) {
        return entries.containsKey(objectId);
    }

    public void sync() {
        Set<Integer> wanted = new HashSet<>();
        java.util.List<SceneNode> hostNodes = new ArrayList<>(store.index().nodesWithRenderPath(
                SceneSemantics.RENDER_PATH_HOST_VIEW));
        // FrameLayout child order is draw order; scene frame node order is not
        // guaranteed to be tree order, so add siblings in tree order to keep
        // upper widgets (e.g. PassProButton's sibling ZHButton label) on top.
        java.util.Collections.sort(hostNodes,
                (a, b) -> Integer.compare(store.index().treeOrder(a.objectId),
                        store.index().treeOrder(b.objectId)));
        for (SceneNode node : hostNodes) {
            wanted.add(node.objectId);
        }
        for (Integer id : new ArrayList<>(entries.keySet())) {
            if (!wanted.contains(id)) releaseEntry(id);
        }
        for (SceneNode node : hostNodes) {
            Entry entry = entries.get(node.objectId);
            if (entry != null && !entry.binding.matches(node)) {
                releaseEntry(node.objectId);
                entry = null;
            }
            if (entry == null) {
                HostWidgetAdapter adapter = registry.select(node, diagnostics);
                if (adapter == null) {
                    node.adapterError = "adapter missing";
                    continue;
                }
                ViewBinding binding = null;
                try {
                    binding = adapter.create(widgetContext, node);
                } catch (Throwable error) {
                    node.adapterError = "adapter create failed";
                    diagnostics.recordNodeError(node, String.valueOf(error));
                    continue;
                }
                if (binding == null || binding.view == null) {
                    node.adapterError = "adapter create failed";
                    diagnostics.recordNodeError(node, "adapter create failed");
                    continue;
                }
                entry = new Entry(adapter, binding);
                entries.put(node.objectId, entry);
                diagnostics.adapterCreated();
                binding.node = node;
                try {
                    entry.adapter.describeAccessibility(entry.binding, node);
                } catch (Throwable error) {
                    node.adapterError = "accessibility describe failed";
                    diagnostics.recordNodeError(node, String.valueOf(error));
                }
            } else if (entry.binding.node != node) {
                try {
                    entry.adapter.update(entry.binding, node);
                    diagnostics.adapterUpdated();
                    entry.adapter.describeAccessibility(entry.binding, node);
                } catch (Throwable error) {
                    node.adapterError = "adapter update failed";
                    diagnostics.recordNodeError(node, String.valueOf(error));
                }
                entry.binding.node = node;
                if (node.adapterError != null) {
                    diagnostics.recordNodeError(node, node.adapterError);
                }
            }
            entry.binding.semanticRole = node.semanticRole;
        }
        layoutAll();
    }

    public void layoutAll() {
        rootViews.clear();
        for (Entry entry : entries.values()) {
            layoutEntry(entry);
        }
        for (Entry entry : entries.values()) {
            if (entry.binding.view.getParent() == host) {
                rootViews.put(entry.binding.objectId, entry.binding.view);
            }
        }
    }

    public boolean dispatchInput(int objectId, SceneRoutedEvent event) {
        Entry entry = entries.get(objectId);
        if (entry == null) return false;
        entry.adapter.onInput(entry.binding, event);
        return true;
    }

    /** Positions a non-widget host proxy (e.g. popup anchor) from Scene geometry. */
    public void positionFreeView(View view, SceneNode node) {
        if (view == null || node == null) return;
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        if (view.getParent() != host) {
            detachFrom(view);
            host.addView(view, new FrameLayout.LayoutParams(width, height));
        } else {
            ViewGroup.LayoutParams params = view.getLayoutParams();
            if (params == null || params.width != width || params.height != height) {
                view.setLayoutParams(new FrameLayout.LayoutParams(width, height));
            }
        }
        float[] origin = geometry.absoluteOrigin(node);
        view.setX(origin[0]);
        view.setY(origin[1]);
        if (view.getPivotX() != 0f || view.getPivotY() != 0f) {
            view.setPivotX(0f);
            view.setPivotY(0f);
        }
        float scaleX = geometry.scaleX(node);
        float scaleY = geometry.scaleY(node);
        float rotation = geometry.rotationDegrees(node);
        if (view.getScaleX() != scaleX) view.setScaleX(scaleX);
        if (view.getScaleY() != scaleY) view.setScaleY(scaleY);
        if (view.getRotation() != rotation) view.setRotation(rotation);
    }

    public void releaseAll() {
        for (Integer id : new ArrayList<>(entries.keySet())) releaseEntry(id);
        rootViews.clear();
    }

    private void releaseEntry(int objectId) {
        Entry entry = entries.remove(objectId);
        if (entry == null) return;
        try {
            entry.adapter.release(entry.binding);
        } catch (Throwable error) {
            diagnostics.recordNodeError(null, "adapter release failed: " + error);
        }
        detachFrom(entry.binding.view);
        diagnostics.adapterReleased();
        rootViews.remove(objectId);
    }

    private void detachFrom(View view) {
        if (view == null) return;
        ViewParent parent = view.getParent();
        if (parent instanceof ViewGroup) {
            ((ViewGroup) parent).removeView(view);
        }
    }

    private void layoutEntry(Entry entry) {
        ViewBinding binding = entry.binding;
        View view = binding.view;
        SceneNode node = store.node(binding.objectId);
        if (node == null) return;
        binding.node = node;

        SceneNode ancestor = nearestHostAncestor(node);
        View ancestorView = null;
        if (ancestor != null) {
            Entry ancestorEntry = entries.get(ancestor.objectId);
            if (ancestorEntry != null && ancestorEntry.binding.view instanceof ViewGroup) {
                ancestorView = ancestorEntry.binding.view;
            }
        }
        ViewGroup parent = ancestorView instanceof ViewGroup
                ? (ViewGroup) ancestorView : host;

        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        if (node.parentId == -1 && width <= 1 && height <= 1
                && store.frame() != null) {
            width = Math.max(1, store.frame().viewportWidth);
            height = Math.max(1, store.frame().viewportHeight);
        }
        if (view.getParent() != parent) {
            detachFrom(view);
            ViewGroup.LayoutParams params = parent instanceof FrameLayout
                    ? new FrameLayout.LayoutParams(width, height)
                    : new ViewGroup.LayoutParams(width, height);
            parent.addView(view, params);
        } else {
            ViewGroup.LayoutParams params = view.getLayoutParams();
            if (params == null || params.width != width || params.height != height) {
                ViewGroup.LayoutParams next = parent instanceof FrameLayout
                        ? new FrameLayout.LayoutParams(width, height)
                        : new ViewGroup.LayoutParams(width, height);
                view.setLayoutParams(next);
            }
        }
        float[] origin = geometry.absoluteOrigin(node);
        float positionX = origin[0];
        float positionY = origin[1];
        if (ancestorView != null) {
            float[] ancestorOrigin = geometry.absoluteOrigin(ancestor);
            positionX -= ancestorOrigin[0];
            positionY -= ancestorOrigin[1];
        }
        if (view.getX() != positionX) view.setX(positionX);
        if (view.getY() != positionY) view.setY(positionY);
        if (view.getPivotX() != 0f) view.setPivotX(0f);
        if (view.getPivotY() != 0f) view.setPivotY(0f);
        final float scaleX = geometry.scaleX(node) * geometry.stretchScaleX(node);
        final float scaleY = geometry.scaleY(node) * geometry.stretchScaleY(node);
        final float rotation = geometry.rotationDegrees(node);
        if (view.getScaleX() != scaleX) view.setScaleX(scaleX);
        if (view.getScaleY() != scaleY) view.setScaleY(scaleY);
        if (view.getRotation() != rotation) view.setRotation(rotation);

        Rect clip = clipResolver.combinedClip(node);
        int drawerEdge = clipResolver.drawerClipEdge(node);
        if (drawerEdge > 0) {
            int viewWidth = host.getWidth() > 0 ? host.getWidth()
                    : (store.frame() == null ? 0 : store.frame().viewportWidth);
            int viewHeight = host.getHeight() > 0 ? host.getHeight()
                    : (store.frame() == null ? 0 : store.frame().viewportHeight);
            Rect drawerClip = overlay.drawerIsEnd()
                    ? new Rect(0, 0, drawerEdge, viewHeight)
                    : new Rect(drawerEdge, 0, viewWidth, viewHeight);
            if (clip == null) {
                clip = drawerClip;
            } else if (!clip.intersect(drawerClip)) {
                clip.setEmpty();
            }
        }
        boolean visible = geometry.isEffectivelyVisible(node);
        if (visible && editor.isBound(node.objectId)) visible = false;
        if (visible && clip != null && clip.isEmpty()) visible = false;
        if (clip != null) {
            Rect local = new Rect(
                    Math.round(clip.left - origin[0]),
                    Math.round(clip.top - origin[1]),
                    Math.round(clip.right - origin[0]),
                    Math.round(clip.bottom - origin[1]));
            if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
                local.intersect(0, 0, width, height);
            }
            Rect current = view.getClipBounds();
            if (!local.equals(current)) view.setClipBounds(local);
        } else if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
            Rect local = new Rect(0, 0, width, height);
            if (!local.equals(view.getClipBounds())) view.setClipBounds(local);
        } else if (view.getClipBounds() != null) {
            view.setClipBounds(null);
        }
        int visibility = visible ? View.VISIBLE : View.INVISIBLE;
        if (view.getVisibility() != visibility) view.setVisibility(visibility);
        // A host ancestor that is itself a host ViewGroup already applies its own
        // alpha through the view hierarchy; a host ancestor that is a sibling
        // leaf is a separate layer, so the child must not multiply ancestor alpha
        // again. Likewise, a canvas ancestor with a background (e.g. PassProButton
        // alpha 0.3 with the rounded blue background drawn by the scene painter)
        // has already alpha-blended its background; fading the white label again
        // would turn it grey instead of the direct-install white text.
        float alpha = ancestor != null ? node.alpha : hostAlpha(node);
        if (view.getAlpha() != alpha) view.setAlpha(alpha);

        com.nestvm.host.scene.model.SceneLayer activeOverlay =
                overlay.activeOverlayLayer();
        int focusLayerId = overlay.focusLayerId(activeOverlay);
        boolean coveredByOverlay = activeOverlay != null
                && node.layerId != focusLayerId;
        boolean clickable = (node.flags & SceneSemantics.FLAG_CLICKABLE) != 0;
        if (view.isClickable() != (clickable && !coveredByOverlay)) {
            view.setClickable(clickable && !coveredByOverlay);
        }
    }

    private float hostAlpha(SceneNode node) {
        float alpha = Math.max(0f, Math.min(1f, node.alpha));
        SceneNode current = node.parentId == -1 ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            float a = Math.max(0f, Math.min(1f, current.alpha));
            if (a < 1f && !hasCanvasBackground(current)) alpha *= a;
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return alpha;
    }

    private static boolean hasCanvasBackground(SceneNode node) {
        return node.drawResourceId != 0 || node.backgroundResourceId != 0
                || node.guestBackgroundResource != 0 || node.backgroundColor != 0;
    }

    private SceneNode nearestHostAncestor(SceneNode node) {
        SceneNode current = node.parentId == -1 ? null : store.node(node.parentId);
        for (int depth = 0; current != null && depth < 128; depth++) {
            if (entries.containsKey(current.objectId)) return current;
            if (current.parentId == -1) break;
            current = store.node(current.parentId);
        }
        return null;
    }
}
