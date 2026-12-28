package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.graphics.Bitmap;
import android.widget.ImageView;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneResource;
import com.nestvm.host.scene.model.SceneSemantics;

/** ImageView adapter for HOST_VIEW images. CANVAS images stay in ScenePainter. */
public final class ImageAdapter implements HostWidgetAdapter {
    private static final class State {
        String cacheKey;
        Bitmap bitmap;
    }

    private final SceneAdapterEnvironment environment;

    public ImageAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_IMAGE;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        ImageView view = new ImageView(context);
        ViewBinding binding = new ViewBinding(view, node);
        binding.adapterState = new State();
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (!(binding.view instanceof ImageView)) return;
        ImageView view = (ImageView) binding.view;
        State state = binding.adapterState instanceof State
                ? (State) binding.adapterState : null;
        if (state == null) {
            state = new State();
            binding.adapterState = state;
        }
        String key = cacheKey(node);
        if (!key.equals(state.cacheKey)) {
            Bitmap oldBitmap = state.bitmap;
            Bitmap bitmap = NodeImageSupport.load(environment,
                    view.getContext(), node);
            if (bitmap == null && (node.imageResourceId != 0
                    || node.guestImageResource != 0)) {
                node.adapterError = "image decode failed";
                view.setImageDrawable(null);
            } else {
                view.setImageBitmap(bitmap);
            }
            state.cacheKey = key;
            state.bitmap = bitmap;
            if (oldBitmap != null && oldBitmap != bitmap
                    && !oldBitmap.isRecycled()) {
                oldBitmap.recycle();
            }
        }
        view.setScaleType(scaleType(node.imageScaleType));
        int imageTint = node.imageTint != 0 ? node.imageTint : node.backgroundTint;
        if (imageTint != 0) {
            view.setColorFilter(imageTint);
        } else {
            view.clearColorFilter();
        }
        HostViewSupport.describeAccessibility(view, node);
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
        if (binding.view instanceof ImageView) {
            ((ImageView) binding.view).setImageDrawable(null);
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

    private String cacheKey(SceneNode node) {
        if (node.guestImageResource != 0) {
            return "guest:" + node.processId + ":" + node.windowId + ":"
                    + node.guestImageResource + ":" + node.generation;
        }
        if (node.imageResourceId != 0) {
            SceneResource resource = environment.resource(node.imageResourceId);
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

    private static ImageView.ScaleType scaleType(int ordinal) {
        switch (ordinal) {
            case 0: return ImageView.ScaleType.MATRIX;
            case 1: return ImageView.ScaleType.FIT_XY;
            case 2: return ImageView.ScaleType.FIT_START;
            case 3: return ImageView.ScaleType.FIT_CENTER;
            case 4: return ImageView.ScaleType.FIT_END;
            case 5: return ImageView.ScaleType.CENTER;
            case 6: return ImageView.ScaleType.CENTER_CROP;
            case 7: return ImageView.ScaleType.CENTER_INSIDE;
            default: return ImageView.ScaleType.FIT_CENTER;
        }
    }
}
