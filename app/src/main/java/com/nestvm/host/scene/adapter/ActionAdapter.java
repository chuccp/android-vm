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
        android.graphics.drawable.GradientDrawable buttonFill;
        int buttonFillColor;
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
        if (view instanceof Button || view instanceof ImageButton) {
            // 平台默认填充按钮/图像按钮外观：4dp 圆角、左右 4dp / 上下 6dp
            // inset 的填充形状（btn_default_mtrl_shape）。
            float density = context.getResources().getDisplayMetrics().density;
            android.graphics.drawable.GradientDrawable fill =
                    new android.graphics.drawable.GradientDrawable();
            fill.setColor(0xFFD6D7D7);
            fill.setCornerRadius(4f * density);
            int insetH = (int) (4f * density);
            int insetV = (int) (6f * density);
            android.graphics.drawable.InsetDrawable background =
                    new android.graphics.drawable.InsetDrawable(
                            fill, insetH, insetV, insetH, insetV);
            view.setBackground(background);
            view.setElevation(0f);
            if (view instanceof Button) {
                // Guest 侧换行/单行判定与按钮宽度使用同一文本度量；宿主 Button 主题默认
                // 字重/字距略宽会在同一 bounds 内裁掉末尾字符，这里保持度量口径一致。
                ((Button) view).setTypeface(android.graphics.Typeface.DEFAULT);
                ((Button) view).setLetterSpacing(0f);
            } else {
                ImageButton imageButton = (ImageButton) view;
                int padH = (int) (4f * density) + (int) (8f * density);
                int padV = (int) (6f * density) + (int) (4f * density);
                imageButton.setPadding(padH, padV, padH, padV);
                imageButton.setScaleType(android.widget.ImageView.ScaleType.CENTER);
            }
        }
        ViewBinding binding = new ViewBinding(view, node);
        State created = new State();
        if (view.getBackground() instanceof android.graphics.drawable.InsetDrawable) {
            android.graphics.drawable.Drawable inner =
                    ((android.graphics.drawable.InsetDrawable) view.getBackground()).getDrawable();
            if (inner instanceof android.graphics.drawable.GradientDrawable) {
                created.buttonFill = (android.graphics.drawable.GradientDrawable) inner;
                created.buttonFillColor = 0xFFD6D7D7;
            }
        }
        binding.adapterState = created;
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
                Bitmap bitmap = NodeImageSupport.load(environment,
                        button.getContext(), node);
                button.setImageBitmap(bitmap);
                state.bitmap = bitmap;
                if (bitmap == null && (node.imageResourceId != 0
                        || node.guestImageResource != 0)) {
                    node.adapterError = "image decode failed";
                }
                state.imageKey = key;
            }
        }
        boolean hasGuestBackground = node.guestBackgroundResource != 0
                || node.backgroundResourceId != 0
                || android.graphics.Color.alpha(node.backgroundColor) != 0;
        boolean preservePlatformButtonBackground = (node.platformWidget()
                == SceneSemantics.PLATFORM_WIDGET_BUTTON
                || node.platformWidget() == SceneSemantics.PLATFORM_WIDGET_IMAGE_BUTTON)
                && !hasGuestBackground;
        if (!preservePlatformButtonBackground) {
            HostViewSupport.applyBackground(binding.view, node, environment);
        } else if (binding.adapterState instanceof State) {
            State state = (State) binding.adapterState;
            if (state.buttonFill != null) {
                boolean focused = (node.flags & SceneSemantics.FLAG_FOCUSED) != 0;
                int color = focused ? 0xFFBCBDBD : 0xFFD6D7D7;
                if (state.buttonFillColor != color) {
                    state.buttonFillColor = color;
                    state.buttonFill.setColor(color);
                    binding.view.invalidate();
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

    @Override
    public void release(ViewBinding binding) {
        if (binding.view instanceof ImageButton) {
            ((ImageButton) binding.view).setImageDrawable(null);
        }
        if (binding.adapterState instanceof State) {
            State state = (State) binding.adapterState;
            // Bitmap 由 SceneAdapterEnvironment 共享缓存持有，会话收尾统一回收。
            state.bitmap = null;
        }
        binding.adapterState = null;
    }

    private String imageKey(SceneNode node) {
        if (node.guestImageResource != 0) {
            return "guest:" + node.guestImageResource;
        }
        if (node.imageResourceId != 0) {
            com.nestvm.host.scene.model.SceneResource resource =
                    environment.resource(node.imageResourceId);
            if (resource == null) return "missing:" + node.imageResourceId;
            long hash = resource.contentHash != 0
                    ? resource.contentHash
                    : resource.bytesHash();
            return "resource:" + hash;
        }
        return "none:" + node.processId + ":" + node.windowId + ":"
                + node.generation;
    }
}
