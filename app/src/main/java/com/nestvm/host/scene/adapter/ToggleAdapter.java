package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.widget.CompoundButton;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.RadioButton;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.ToggleButton;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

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
        if (binding.view instanceof Switch) {
            applySwitchDrawables(binding, node);
        } else {
            applyButtonDrawable(binding, node);
        }
        HostViewSupport.describeAccessibility(binding.view, node);
        binding.node = node;
    }

    private static final class SwitchDrawableState {
        int thumbResource;
        int trackResource;
    }

    /** Switch 自定义 thumb/track drawable（AOSP switchStyle 属性）。 */
    private void applySwitchDrawables(ViewBinding binding, SceneNode node) {
        Switch sw = (Switch) binding.view;
        SwitchDrawableState state = binding.adapterState instanceof SwitchDrawableState
                ? (SwitchDrawableState) binding.adapterState : new SwitchDrawableState();
        int thumbRid = node.guestThumbResource();
        int trackRid = node.guestTrackResource();
        if (state.thumbResource != thumbRid) {
            state.thumbResource = thumbRid;
            sw.setThumbDrawable(thumbRid == 0 ? null
                    : loadGuestDrawable(sw.getContext(), thumbRid));
        }
        if (state.trackResource != trackRid) {
            state.trackResource = trackRid;
            sw.setTrackDrawable(trackRid == 0 ? null
                    : loadGuestDrawable(sw.getContext(), trackRid));
        }
        binding.adapterState = state;
    }

    private Drawable loadGuestDrawable(Context context, int rid) {
        if (rid == 0 || environment == null) return null;
        Drawable cached = environment.guestDrawable(context, rid);
        if (cached == null) return null;
        Drawable.ConstantState state = cached.getConstantState();
        if (state != null) {
            Drawable d = state.newDrawable(context.getResources());
            if (d != null) return d.mutate();
        }
        return cached;
    }

    /** CompoundButton android:button 自定义 drawable（selector/webp 等）。 */
    private void applyButtonDrawable(ViewBinding binding, SceneNode node) {
        if (!(binding.view instanceof CompoundButton)) return;
        int rid = node.guestButtonResource;
        Integer prev = binding.adapterState instanceof Integer
                ? (Integer) binding.adapterState : null;
        if (prev != null && prev.intValue() == rid) return;
        CompoundButton cb = (CompoundButton) binding.view;
        if (rid == 0) {
            binding.adapterState = 0;
            return;
        }
        if (environment == null) return;
        Drawable cached = environment.guestDrawable(cb.getContext(), rid);
        if (cached == null) return;
        Drawable chosen = cached;
        Drawable.ConstantState state = cached.getConstantState();
        if (state != null) {
            Drawable d = state.newDrawable(cb.getResources());
            if (d != null) chosen = d.mutate();
        }
        cb.setButtonDrawable(chosen);
        binding.adapterState = rid;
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
