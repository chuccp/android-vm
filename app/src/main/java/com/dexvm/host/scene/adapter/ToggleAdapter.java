package com.dexvm.host.scene.adapter;

import android.content.Context;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.RadioButton;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.ToggleButton;

import com.dexvm.host.scene.controller.SceneRoutedEvent;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;

/** CheckBox/RadioButton/Switch/ToggleButton/CheckedTextView adapter. */
public final class ToggleAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public ToggleAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && (node.semanticRole == SceneSemantics.SCENE_ROLE_TOGGLE
                || node.semanticRole == SceneSemantics.SCENE_ROLE_CHOICE);
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        android.view.View view;
        switch (node.platformWidget()) {
            case SceneSemantics.PLATFORM_WIDGET_RADIO_BUTTON:
                view = new RadioButton(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_SWITCH:
                view = new Switch(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_TOGGLE_BUTTON:
                view = new ToggleButton(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_CHECKED_TEXT_VIEW:
                view = new CheckedTextView(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_CHECK_BOX:
                view = new CheckBox(context);
                break;
            default:
                view = node.semanticRole == SceneSemantics.SCENE_ROLE_CHOICE
                        ? new RadioButton(context) : new CheckBox(context);
        }
        ViewBinding binding = new ViewBinding(view, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        HostViewSupport.applyWidgetState(binding.view, node);
        if (binding.view instanceof TextView) {
            HostViewSupport.syncText((TextView) binding.view, node);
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
