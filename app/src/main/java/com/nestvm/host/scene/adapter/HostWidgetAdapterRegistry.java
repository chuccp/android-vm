package com.nestvm.host.scene.adapter;

import com.nestvm.host.scene.diagnostics.SceneDiagnostics;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

import java.util.ArrayList;
import java.util.List;

/**
 * Selects exactly one adapter by semantic role, visual traits and render path:
 * exact role + required traits first, then the generic adapter for that role.
 */
public final class HostWidgetAdapterRegistry {
    private static final class Entry {
        final int requiredTraits;
        final HostWidgetAdapter adapter;
        Entry(int requiredTraits, HostWidgetAdapter adapter) {
            this.requiredTraits = requiredTraits;
            this.adapter = adapter;
        }
    }

    private final List<Entry> entries = new ArrayList<>();

    public void register(int requiredTraits, HostWidgetAdapter adapter) {
        entries.add(new Entry(requiredTraits, adapter));
    }

    public HostWidgetAdapter select(SceneNode node, SceneDiagnostics diagnostics) {
        if (node == null) return null;
        List<HostWidgetAdapter> exact = new ArrayList<>();
        List<HostWidgetAdapter> generic = new ArrayList<>();
        for (Entry entry : entries) {
            if (entry.requiredTraits != 0
                    && (node.visualTraits & entry.requiredTraits)
                            != entry.requiredTraits) {
                continue;
            }
            if (!entry.adapter.supports(node)) continue;
            if (entry.requiredTraits != 0) exact.add(entry.adapter);
            else generic.add(entry.adapter);
        }
        if (exact.size() == 1) return exact.get(0);
        if (exact.size() > 1) {
            if (diagnostics != null) diagnostics.recordAdapterMissing(node);
            return null;
        }
        if (generic.size() == 1) return generic.get(0);
        if (diagnostics != null) diagnostics.recordAdapterMissing(node);
        return null;
    }

    public int size() {
        return entries.size();
    }

    public boolean requiresHostView(SceneNode node) {
        return node != null && node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW;
    }
}
