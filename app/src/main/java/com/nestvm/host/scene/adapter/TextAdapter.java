package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.widget.TextView;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** Host TextView adapter for explicitly HOST_VIEW TEXT_DISPLAY nodes. */
public final class TextAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public TextAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_TEXT_DISPLAY;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        TextView view = new TextView(context);
        ViewBinding binding = new ViewBinding(view, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (!(binding.view instanceof TextView)) return;
        HostViewSupport.syncText((TextView) binding.view, node);
        HostViewSupport.applyBackground(binding.view, node, environment);
        HostViewSupport.describeAccessibility(binding.view, node);
        binding.node = node;
    }

    @Override
    public void onInput(ViewBinding binding, SceneRoutedEvent event) {
    }

    @Override
    public void describeAccessibility(ViewBinding binding, SceneNode node) {
        HostViewSupport.describeAccessibility(binding.view, node);
    }

    @Override
    public void release(ViewBinding binding) {
    }
}
