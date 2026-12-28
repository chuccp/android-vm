package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.Bitmap;
import android.widget.Button;
import android.widget.ImageButton;
import android.widget.TextView;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** Primary action button adapter. */
public final class ActionAdapter implements HostWidgetAdapter {
    private static final class State {
        String imageKey;
        Bitmap bitmap;
    }

    private final SceneAdapterEnvironment environment;

    public ActionAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_ACTION_CLICK;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        android.view.View view = node.platformWidget()
                == SceneSemantics.PLATFORM_WIDGET_IMAGE_BUTTON
                ? new ImageButton(context) : new Button(context);
        ViewBinding binding = new ViewBinding(view, node);
        binding.adapterState = new State();
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (binding.view instanceof TextView) {
            HostViewSupport.syncText((TextView) binding.view, node);
        }
        if (binding.view instanceof ImageButton) {
            ImageButton button = (ImageButton) binding.view;
            String key = imageKey(node);
            State state = binding.adapterState instanceof State
                    ? (State) binding.adapterState : null;
            if (state == null) {
                state = new State();
                binding.adapterState = state;
            }
            if (!key.equals(state.imageKey)) {
                Bitmap oldBitmap = state.bitmap;
                Bitmap bitmap = NodeImageSupport.load(environment,
                        button.getContext(), node);
                button.setImageBitmap(bitmap);
                state.bitmap = bitmap;
                if (bitmap == null && (node.imageResourceId != 0
                        || node.guestImageResource != 0)) {
                    node.adapterError = "image decode failed";
                }
                state.imageKey = key;
                if (oldBitmap != null && oldBitmap != bitmap
                        && !oldBitmap.isRecycled()) {
                    oldBitmap.recycle();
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
        if (binding.view instanceof ImageButton) {
            ((ImageButton) binding.view).setImageDrawable(null);
        }
        if (binding.adapterState instanceof State) {
            State state = (State) binding.adapterState;
            if (state.bitmap != null && !state.bitmap.isRecycled()) {
                state.bitmap.recycle();
            }
            state.bitmap = null;
        }
        binding.adapterState = null;
    }

    private String imageKey(SceneNode node) {
        if (node.guestImageResource != 0) {
            return "guest:" + node.processId + ":" + node.windowId + ":"
                    + node.guestImageResource + ":" + node.generation;
        }
        if (node.imageResourceId != 0) {
            com.nestvm.host.scene.model.SceneResource resource =
                    environment.resource(node.imageResourceId);
            if (resource == null) return "missing:" + node.imageResourceId;
            long hash = resource.contentHash != 0
                    ? resource.contentHash
                    : resource.bytesHash();
            return "resource:" + node.processId + ":" + node.windowId + ":"
                    + resource.processId + ":" + node.imageResourceId + ":"
                    + resource.generation + ":" + hash;
        }
        return "none:" + node.processId + ":" + node.windowId + ":"
                + node.generation;
    }
}
