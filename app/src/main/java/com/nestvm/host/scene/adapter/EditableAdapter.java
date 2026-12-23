package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.text.InputType;
import android.widget.AutoCompleteTextView;
import android.widget.EditText;
import android.widget.SearchView;
import android.widget.TextView;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** Host text input adapter. IME is coordinated by EditorController. */
public final class EditableAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public EditableAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_TEXT_EDITABLE;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        android.view.View view;
        int widget = node.platformWidget();
        if (widget == SceneSemantics.PLATFORM_WIDGET_SEARCH_VIEW) {
            view = new SearchView(context);
        } else if (widget == SceneSemantics.PLATFORM_WIDGET_AUTO_COMPLETE) {
            view = new AutoCompleteTextView(context);
        } else {
            view = new EditText(context);
        }
        ViewBinding binding = new ViewBinding(view, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (binding.view instanceof SearchView) {
            HostViewSupport.applyWidgetState(binding.view, node);
        } else if (binding.view instanceof TextView) {
            TextView text = (TextView) binding.view;
            HostViewSupport.syncText(text, node);
            HostViewSupport.applyHint(text, node);
            if (text instanceof EditText && node.inputType != 0) {
                int type = node.inputType;
                if ((type & InputType.TYPE_MASK_CLASS) == 0) {
                    type = InputType.TYPE_CLASS_TEXT;
                }
                if (text.getInputType() != type) text.setInputType(type);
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
