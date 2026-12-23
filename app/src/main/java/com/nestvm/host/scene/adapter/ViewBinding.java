package com.nestvm.host.scene.adapter;

import android.view.View;

import com.nestvm.host.scene.model.SceneNode;

/** Binding keyed by processId/windowId/objectId/generation. */
public final class ViewBinding {
    public final View view;
    public final int processId;
    public final int windowId;
    public final int objectId;
    public final int generation;
    public int semanticRole;
    public SceneNode node;
    public Object adapterState;
    public String pluginId;

    public ViewBinding(View view, SceneNode node) {
        this.view = view;
        this.processId = node.processId;
        this.windowId = node.windowId;
        this.objectId = node.objectId;
        this.generation = node.generation;
        this.semanticRole = node.semanticRole;
        this.node = node;
    }

    public boolean matches(SceneNode candidate) {
        return candidate != null && processId == candidate.processId
                && windowId == candidate.windowId && objectId == candidate.objectId
                && generation == candidate.generation;
    }
}
