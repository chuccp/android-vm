package com.dexvm.host.scene.adapter;

import android.content.Context;

import com.dexvm.host.scene.GuestSurfaceHostView;
import com.dexvm.host.scene.controller.SceneRoutedEvent;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;

/** PLUGIN adapter for native Surface surfaces. */
public final class SurfaceAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public SurfaceAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_PLUGIN
                && node.semanticRole == SceneSemantics.SCENE_ROLE_SURFACE;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        GuestSurfaceHostView view = new GuestSurfaceHostView(context, environment.apkPath());
        ViewBinding binding = new ViewBinding(view, node);
        binding.pluginId = "surface:" + node.objectId;
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (binding.view instanceof GuestSurfaceHostView) {
            ((GuestSurfaceHostView) binding.view).bind(node);
            binding.view.setContentDescription(node.contentDescription);
        }
        binding.node = node;
    }

    @Override
    public void onInput(ViewBinding binding, SceneRoutedEvent event) {
    }

    @Override
    public void describeAccessibility(ViewBinding binding, SceneNode node) {
        binding.view.setContentDescription(node.contentDescription);
    }

    @Override
    public void release(ViewBinding binding) {
        if (binding.view instanceof GuestSurfaceHostView) {
            ((GuestSurfaceHostView) binding.view).unbind();
        }
    }
}
