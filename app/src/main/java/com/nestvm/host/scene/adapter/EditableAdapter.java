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
            SearchView search = (SearchView) binding.view;
            boolean iconifiedByDefault = node.searchIconifiedByDefault();
            if (search.isIconifiedByDefault() != iconifiedByDefault) {
                search.setIconifiedByDefault(iconifiedByDefault);
            }
            if (search.isIconified() != iconifiedByDefault) {
                search.setIconified(iconifiedByDefault);
            }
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
        if (binding.view instanceof EditText) {
            com.nestvm.host.scene.model.SceneTypedProperty platformBg =
                    node.typedProperties.get(
                            SceneSemantics.PROPERTY_KEY_PLATFORM_BACKGROUND);
            if (platformBg != null && platformBg.uint32Value() != 0) {
                android.graphics.drawable.Drawable bg = binding.view.getBackground();
                if (bg == null || bg instanceof android.graphics.drawable.ColorDrawable) {
                    android.graphics.drawable.Drawable restored =
                            defaultEditBackground(binding.view.getContext());
                    if (restored != null) {
                        if (node.backgroundTint != 0) restored.setTint(node.backgroundTint);
                        binding.view.setBackground(restored);
                    }
                }
            }
        }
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

    private static android.graphics.drawable.Drawable.ConstantState sDefaultEditBgState;
    private static boolean sDefaultEditBgResolved;

    private static android.graphics.drawable.Drawable defaultEditBackground(
            Context context) {
        if (!sDefaultEditBgResolved) {
            sDefaultEditBgResolved = true;
            try {
                EditText probe = new EditText(context);
                android.graphics.drawable.Drawable drawable = probe.getBackground();
                if (drawable != null) sDefaultEditBgState = drawable.getConstantState();
            } catch (Throwable ignored) {
            }
        }
        if (sDefaultEditBgState == null) return null;
        android.graphics.drawable.Drawable drawable =
                sDefaultEditBgState.newDrawable(context.getResources());
        return drawable != null ? drawable.mutate() : null;
    }

    @Override
    public void release(ViewBinding binding) {
    }
}
