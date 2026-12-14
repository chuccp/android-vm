package com.dexvm.host.scene;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Rect;
import android.net.Uri;
import android.view.Surface;
import android.view.TextureView;
import android.view.MotionEvent;
import android.view.View;
import android.webkit.WebView;
import android.widget.FrameLayout;
import android.widget.VideoView;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;

/**
 * Pooled platform child-surface adapter. It is used only for Scene nodes that
 * explicitly request Surface/Texture/Video/WebView semantics.
 */
public final class GuestSurfaceHostView extends FrameLayout {
    private final SceneMediaResolver mediaResolver;
    private int objectId;
    private int boundRole = -1;
    private String boundPayload = "";
    private int guestSurfaceId;
    private boolean platformContent;
    private Surface hostSurface;
    private View content;
    private int touchDownCount;
    private int touchUpCount;

    public GuestSurfaceHostView(Context context, String apkPath) {
        super(context);
        mediaResolver = new SceneMediaResolver(context, apkPath);
        setClipChildren(true);
    }

    public int boundObjectId() {
        return objectId;
    }

    public int touchDownCount() {
        return touchDownCount;
    }

    public int touchUpCount() {
        return touchUpCount;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (event != null) {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) touchDownCount++;
            else if (action == MotionEvent.ACTION_UP
                    || action == MotionEvent.ACTION_CANCEL) touchUpCount++;
        }
        return super.dispatchTouchEvent(event);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        // A bare surface shell (TextureView) has no clickable child to keep
        // the touch target alive. Consume the gesture at the plugin boundary
        // so Android keeps delivering MOVE/UP/CANCEL here instead of falling
        // back to the Scene view and accidentally sending guest raw touches.
        return true;
    }

    public void bind(SceneNode node) {
        objectId = node.objectId;
        String payload = node.text == null ? "" : node.text;
        if (boundRole == node.semanticRole && payload.equals(boundPayload)
                && guestSurfaceId == node.guestSurfaceId && content != null) {
            applyNode(node);
            return;
        }
        releaseContent();
        boundRole = node.semanticRole;
        boundPayload = payload;
        guestSurfaceId = node.guestSurfaceId;
        platformContent = usesPlatformContent(node);
        if (node.semanticRole == SceneSemantics.SCENE_ROLE_WEB_CONTENT) {
            WebView web = new WebView(getContext());
            web.setBackgroundColor(Color.WHITE);
            // 无 viewport 的 loadData 载荷会被 WebView 当成"窄布局的桌面页"处理：
            // 启用 wide viewport + 文本自动放大（font boosting），16px CSS 被放大
            // 十余倍，整块只剩"Offline W"几个巨字且溢出边界。固定布局宽度、
            // 关闭总览缩放与字号缩放，让 CSS px 与设备 px 一一对应。
            android.webkit.WebSettings settings = web.getSettings();
            settings.setUseWideViewPort(false);
            settings.setLoadWithOverviewMode(false);
            settings.setTextZoom(100);
            settings.setJavaScriptEnabled(false);
            web.setInitialScale(100);
            web.loadDataWithBaseURL(null, payload, "text/html", "UTF-8", null);
            content = web;
        } else if (isVideoPayload(payload)) {
            VideoView video = new VideoView(getContext());
            String resolved = mediaResolver.resolve(payload);
            if (resolved != null) {
                if (resolved.startsWith("content://")) {
                    video.setVideoURI(Uri.parse(resolved));
                } else {
                    video.setVideoPath(resolved);
                }
                video.setOnPreparedListener(media -> media.start());
            }
            content = video;
        } else {
            TextureView texture = new TextureView(getContext());
            texture.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
                @Override
                public void onSurfaceTextureAvailable(
                        android.graphics.SurfaceTexture surface, int width, int height) {
                    registerHostSurface(texture);
                }

                @Override
                public void onSurfaceTextureSizeChanged(
                        android.graphics.SurfaceTexture surface, int width, int height) {
                }

                @Override
                public boolean onSurfaceTextureDestroyed(
                        android.graphics.SurfaceTexture surface) {
                    releaseHostSurface();
                    return true;
                }

                @Override
                public void onSurfaceTextureUpdated(
                        android.graphics.SurfaceTexture surface) {
                }
            });
            content = texture;
        }
        addView(content, new FrameLayout.LayoutParams(
                LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        if (content instanceof TextureView) registerHostSurface((TextureView) content);
        applyNode(node);
    }

    public void unbind() {
        objectId = 0;
        boundRole = -1;
        boundPayload = "";
        releaseContent();
    }

    public void applyNode(SceneNode node) {
        boolean visible = (node.flags & SceneSemantics.FLAG_VISIBLE) != 0;
        boolean presentationReady = node.surfaceExternalActive || platformContent;
        boolean textureShell = content instanceof TextureView;
        if (textureShell) {
            // A TextureView only receives a SurfaceTexture while its host is
            // visible. Keep the shell attached for registration, but make the
            // texture fully transparent until Guest actually activates EGL.
            if (getVisibility() != VISIBLE) setVisibility(VISIBLE);
            float shellAlpha = visible ? Math.max(0.01f, node.alpha) : 0.01f;
            if (getAlpha() != shellAlpha) setAlpha(shellAlpha);
            float contentAlpha = node.surfaceExternalActive ? 1f : 0f;
            if (content.getAlpha() != contentAlpha) content.setAlpha(contentAlpha);
            if (content.getVisibility() != VISIBLE) content.setVisibility(VISIBLE);
        } else {
            if (getAlpha() != node.alpha) setAlpha(node.alpha);
            int visibility = visible && presentationReady ? VISIBLE : INVISIBLE;
            if (getVisibility() != visibility) setVisibility(visibility);
        }
        float rotation = (float) Math.toDegrees(
                Math.atan2(node.matrix[3], node.matrix[0]));
        if (getRotation() != rotation) setRotation(rotation);
        float scaleX = (float) Math.hypot(node.matrix[0], node.matrix[3]);
        float scaleY = (float) Math.hypot(node.matrix[1], node.matrix[4]);
        if (getScaleX() != scaleX) setScaleX(scaleX);
        if (getScaleY() != scaleY) setScaleY(scaleY);
        // Position/placement is owned by SurfaceController.setX/Y from Scene
        // geometry. Do not overwrite translation from node.matrix here: that
        // overwrote the resolved origin with the node-local matrix translation
        // (usually zero), pinning VideoView/WebView/Surface at the window's
        // top-left after drawer navigation and scroll.
        float z = Math.max(0f, node.elevation + node.zOrder);
        if (getZ() != z) setZ(z);
        if ((node.flags & SceneSemantics.FLAG_CLIP_TO_BOUNDS) != 0) {
            Rect local = new Rect(0, 0,
                    Math.max(0, node.bounds[2] - node.bounds[0]),
                    Math.max(0, node.bounds[3] - node.bounds[1]));
            if (!local.equals(getClipBounds())) setClipBounds(local);
        } else if (getClipBounds() != null) {
            setClipBounds(null);
        }
    }

    /** Applies ancestor-aware alpha to plugin content after applyNode. */
    public void applyEffectiveAlpha(SceneNode node, float effectiveAlpha) {
        float alpha;
        if (content instanceof TextureView) {
            alpha = node.surfaceExternalActive
                    ? Math.max(0.01f, effectiveAlpha) : 0.01f;
        } else {
            alpha = effectiveAlpha;
        }
        if (getAlpha() != alpha) setAlpha(alpha);
    }

    public static boolean usesPlatformContent(SceneNode node) {
        return node.semanticRole == SceneSemantics.SCENE_ROLE_WEB_CONTENT
                || isVideoPayload(node.text);
    }

    private static boolean isVideoPayload(String payload) {
        return payload != null
                && (payload.endsWith(".mp4") || payload.endsWith(".webm")
                || payload.endsWith(".mkv") || payload.startsWith("android.resource://")
                || payload.startsWith("content://"));
    }

    private void releaseContent() {
        releaseHostSurface();
        if (content instanceof VideoView) {
            ((VideoView) content).stopPlayback();
        } else if (content instanceof WebView) {
            ((WebView) content).stopLoading();
            ((WebView) content).destroy();
        }
        removeAllViews();
        content = null;
    }

    private void registerHostSurface(TextureView texture) {
        if (guestSurfaceId == 0 || hostSurface != null || !texture.isAvailable()) return;
        hostSurface = new Surface(texture.getSurfaceTexture());
        NativeBridge.nativeRegisterExternalSurface(guestSurfaceId, hostSurface);
    }

    private void releaseHostSurface() {
        int previousSurfaceId = guestSurfaceId;
        if (previousSurfaceId != 0) {
            NativeBridge.nativeUnregisterExternalSurface(previousSurfaceId);
        }
        if (hostSurface != null) {
            hostSurface.release();
            hostSurface = null;
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        releaseContent();
        super.onDetachedFromWindow();
    }
}
