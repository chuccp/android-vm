package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.widget.Toolbar;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** Platform Toolbar adapter for explicitly HOST_VIEW TOOLBAR nodes. */
public final class ToolbarAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public ToolbarAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_TOOLBAR;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        Toolbar toolbar = new Toolbar(context);
        ViewBinding binding = new ViewBinding(toolbar, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (binding.view instanceof Toolbar) {
            Toolbar toolbar = (Toolbar) binding.view;
            toolbar.setTitle(node.text);
            toolbar.setSubtitle(node.subtitle);
            if (node.hasMenu) {
                android.view.Menu menu = toolbar.getMenu();
                if (menu.size() == 0) {
                    menu.add("");
                }
            }
        }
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
