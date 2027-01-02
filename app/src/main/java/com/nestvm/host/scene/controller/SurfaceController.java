package com.nestvm.host.scene.controller;

import android.graphics.Rect;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import com.nestvm.host.scene.SurfaceHostView;
import com.nestvm.host.scene.adapter.HostWidgetAdapter;
import com.nestvm.host.scene.adapter.HostWidgetAdapterRegistry;
import com.nestvm.host.scene.adapter.ViewBinding;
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

/** Owns Surface/WebView/plugin views and their z-order/visibility lifecycle. */
public final class SurfaceController {
    private static final class Entry {
        final HostWidgetAdapter adapter;
        final ViewBinding binding;
        Entry(HostWidgetAdapter adapter, ViewBinding binding) {
            this.adapter = adapter;
            this.binding = binding;
        }
    }

    private final FrameLayout host;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private final SceneClipResolver clips;
    private final HostWidgetAdapterRegistry registry;
    private final SceneDiagnostics diagnostics;
    private final Map<Integer, Entry> entries = new LinkedHashMap<>();
    private final Map<Integer, View> views = new HashMap<>();

    public SurfaceController(FrameLayout host, SceneStore store,
                             SceneGeometry geometry, SceneClipResolver clips,
                             HostWidgetAdapterRegistry registry,
                             SceneDiagnostics diagnostics) {
        this.host = host;
        this.store = store;
        this.geometry = geometry;
        this.clips = clips;
        this.registry = registry;
        this.diagnostics = diagnostics;
    }

    public Map<Integer, View> views() {
        return views;
    }

    public View viewFor(int objectId) {
        Entry entry = entries.get(objectId);
        return entry == null ? null : entry.binding.view;
    }

    public boolean hasView(int objectId) {
        return entries.containsKey(objectId);
    }

    /**
     * 该插件节点是否由宿主视图直接消费触摸（WebView/VideoView 或外部激活的
     * Surface 呈现）。guest 自绘的 Surface 外壳（TextureView 仅作占位）不能
     * 吃掉触摸，否则地图/相机等 SurfaceView 手势永远收不到。
     */
    public boolean hostConsumesTouch(SceneNode node) {
        if (node == null || !entries.containsKey(node.objectId)) return false;
        return SurfaceHostView.usesPlatformContent(node);
    }

    public void sync() {
        Set<Integer> wanted = new HashSet<>();
        java.util.List<SceneNode> pluginNodes = store.index().nodesWithRenderPath(
                SceneSemantics.RENDER_PATH_PLUGIN);
        for (SceneNode node : pluginNodes) {
            wanted.add(node.objectId);
        }
        for (Integer id : new ArrayList<>(entries.keySet())) {
            if (!wanted.contains(id)) releaseEntry(id);
        }
        for (SceneNode node : pluginNodes) {
            Entry entry = entries.get(node.objectId);
            if (entry != null && !entry.binding.matches(node)) {
                releaseEntry(node.objectId);
                entry = null;
            }
            if (entry == null) {
                HostWidgetAdapter adapter = registry.select(node, diagnostics);
                if (adapter == null) {
                    node.adapterError = "plugin adapter missing";
                    continue;
                }
                ViewBinding binding = null;
                try {
                    binding = adapter.create(host.getContext(), node);
                } catch (Throwable error) {
                    node.adapterError = "plugin create failed";
                    diagnostics.recordNodeError(node, String.valueOf(error));
                    continue;
                }
                if (binding == null || binding.view == null) {
                    node.adapterError = "plugin create failed";
                    diagnostics.recordNodeError(node, "plugin create failed");
                    continue;
                }
                entry = new Entry(adapter, binding);
                entries.put(node.objectId, entry);
                diagnostics.adapterCreated();
                binding.node = node;
            } else if (entry.binding.node != node) {
                try {
                    entry.adapter.update(entry.binding, node);
                    diagnostics.adapterUpdated();
                } catch (Throwable error) {
                    node.adapterError = "plugin update failed";
                    diagnostics.recordNodeError(node, String.valueOf(error));
                }
                entry.binding.node = node;
            }
            try {
                entry.adapter.describeAccessibility(entry.binding, node);
            } catch (Throwable error) {
                node.adapterError = "plugin accessibility describe failed";
                diagnostics.recordNodeError(node, String.valueOf(error));
            }
        }
        views.clear();
        for (Entry entry : entries.values()) {
            layoutEntry(entry);
            views.put(entry.binding.objectId, entry.binding.view);
        }
    }

    public void layoutAll() {
        for (Entry entry : entries.values()) entryLayoutAndRefresh(entry);
    }

    private void entryLayoutAndRefresh(Entry entry) {
        layoutEntry(entry);
        views.put(entry.binding.objectId, entry.binding.view);
    }

    public void releaseAll() {
        for (Integer id : new ArrayList<>(entries.keySet())) releaseEntry(id);
        views.clear();
    }

    private void releaseEntry(int objectId) {
        Entry entry = entries.remove(objectId);
        if (entry == null) return;
        try {
            entry.adapter.release(entry.binding);
        } catch (Throwable error) {
            diagnostics.recordNodeError(null, "plugin release failed: " + error);
        }
        if (entry.binding.view.getParent() instanceof ViewGroup) {
            ((ViewGroup) entry.binding.view.getParent()).removeView(entry.binding.view);
        }
        diagnostics.adapterReleased();
        views.remove(objectId);
    }

    private void layoutEntry(Entry entry) {
        SceneNode node = store.node(entry.binding.objectId);
        if (node == null) return;
        View view = entry.binding.view;
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        if (node.parentId == -1 && width <= 1 && height <= 1
                && store.frame() != null) {
            width = Math.max(1, store.frame().viewportWidth);
            height = Math.max(1, store.frame().viewportHeight);
        }
        if (view.getParent() != host) {
            if (view.getParent() instanceof ViewGroup) {
                ((ViewGroup) view.getParent()).removeView(view);
            }
            host.addView(view, new FrameLayout.LayoutParams(width, height));
        } else {
            ViewGroup.LayoutParams params = view.getLayoutParams();
            if (params == null || params.width != width || params.height != height) {
                view.setLayoutParams(new FrameLayout.LayoutParams(width, height));
            }
        }
        float[] origin = geometry.absoluteOrigin(node);
        if (view.getX() != origin[0]) view.setX(origin[0]);
        if (view.getY() != origin[1]) view.setY(origin[1]);
        if (view.getPivotX() != 0f) view.setPivotX(0f);
        if (view.getPivotY() != 0f) view.setPivotY(0f);
        final float scaleX = geometry.scaleX(node);
        final float scaleY = geometry.scaleY(node);
        final float rotation = geometry.rotationDegrees(node);
        if (view.getScaleX() != scaleX) view.setScaleX(scaleX);
        if (view.getScaleY() != scaleY) view.setScaleY(scaleY);
        if (view.getRotation() != rotation) view.setRotation(rotation);
        if (view instanceof SurfaceHostView) {
            ((SurfaceHostView) view).applyNode(node);
            float effA = geometry.effectiveAlpha(node);
            ((SurfaceHostView) view).applyEffectiveAlpha(node, effA);
            if (node.guestSurfaceId != 0) {
                String key = node.guestSurfaceId + ":" + origin[0] + "," + origin[1]
                        + " " + width + "x" + height
                        + " ext=" + node.surfaceExternalActive
                        + " vis=" + geometry.isEffectivelyVisible(node)
                        + " flags=" + node.flags
                        + " na=" + node.alpha + " eff=" + effA
                        + " va=" + view.getAlpha() + " vv=" + view.getVisibility();
                if (!key.equals(((SurfaceHostView) view).debugState)) {
                    ((SurfaceHostView) view).debugState = key;
                    StringBuilder chain = new StringBuilder();
                    SceneNode cur = node;
                    for (int d = 0; cur != null && d < 16; d++) {
                        chain.append(" <-{id=").append(cur.objectId)
                                .append(" p=").append(cur.parentId)
                                .append(" role=").append(cur.semanticRole)
                                .append(" b=").append(cur.bounds[0]).append(",").append(cur.bounds[1])
                                .append(",").append(cur.bounds[2]).append(",").append(cur.bounds[3])
                                .append(" m=").append(cur.matrix[2]).append(",").append(cur.matrix[5])
                                .append(" sc=").append(cur.scrollOffset[0]).append(",").append(cur.scrollOffset[1])
                                .append(" vx=").append(geometry.viewportOffsetX(cur)).append(",").append(geometry.viewportOffsetY(cur))
                                .append(" rg=").append(cur.scrollRange[0]).append(",").append(cur.scrollRange[1])
                                .append("}");
                        if (cur.parentId == -1) break;
                        cur = store.node(cur.parentId);
                    }
                    android.util.Log.i("NestVmSurface", "layout guest=" + node.guestSurfaceId
                            + " object=" + node.objectId + " " + key + chain);
                }
            }
        }
        // SurfaceHostView 的 TextureView 壳需要常驻 VISIBLE 才能拿到 SurfaceTexture
        // 并注册 ANativeWindow；隐藏语义由壳内 content 的 alpha 控制，这里不再
        // 按场景可见性把它置为 INVISIBLE（否则 native PAG/EGL 永远拿不到窗口）。
        if (!geometry.isEffectivelyVisible(node) && !(view instanceof SurfaceHostView)) {
            if (view.getVisibility() != View.INVISIBLE) {
                view.setVisibility(View.INVISIBLE);
            }
        }
        Rect clip = clips.combinedClip(node);
        if (clip != null) {
            Rect local = new Rect(
                    Math.round(clip.left - origin[0]),
                    Math.round(clip.top - origin[1]),
                    Math.round(clip.right - origin[0]),
                    Math.round(clip.bottom - origin[1]));
            if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
                local.intersect(0, 0, width, height);
            }
            if (!local.equals(view.getClipBounds())) {
                view.setClipBounds(local);
            }
        } else if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
            Rect local = new Rect(0, 0, width, height);
            if (!local.equals(view.getClipBounds())) {
                view.setClipBounds(local);
            }
        } else if (view.getClipBounds() != null) {
            view.setClipBounds(null);
        }
    }
}
