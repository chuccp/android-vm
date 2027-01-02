package com.nestvm.host.scene;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Rect;
import android.net.Uri;
import android.view.Surface;
import android.view.TextureView;
import android.view.MotionEvent;
import android.view.View;
import android.webkit.JsPromptResult;
import android.webkit.JsResult;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.VideoView;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/**
 * Pooled platform child-surface adapter. It is used only for Scene nodes that
 * explicitly request Surface/Texture/Video/WebView semantics.
 */
public final class SurfaceHostView extends FrameLayout {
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
    private int appliedWebSettings = -1;
    private int appliedWebTextZoom = -1;
    private String appliedWebUserAgent = "";
    private int appliedWebScriptSeq = 0;
    private String pendingWebScript = "";
    private int lastWebProgress = -1;
    private int surfaceUpdateCount;
    private boolean webPageFinished;
    private boolean webPayloadLoaded;
    private String loadedWebPayload = "";
    public String debugState = "";

    public SurfaceHostView(Context context, String apkPath) {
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
        boolean reuseWebView = node.semanticRole == SceneSemantics.SCENE_ROLE_WEB_CONTENT
                && boundRole == node.semanticRole && content != null
                && guestSurfaceId == node.guestSurfaceId;
        if (boundRole == node.semanticRole
                && (reuseWebView || payload.equals(boundPayload))
                && guestSurfaceId == node.guestSurfaceId && content != null) {
            boundPayload = payload;
            applyNode(node);
            return;
        }
        android.util.Log.i("NestVmSurface", "bind-new object=" + node.objectId + " role=" + node.semanticRole + " gid=" + node.guestSurfaceId + " oldGid=" + guestSurfaceId);
        releaseContent();
        boundRole = node.semanticRole;
        boundPayload = payload;
        guestSurfaceId = node.guestSurfaceId;
        platformContent = usesPlatformContent(node);
        if (node.semanticRole == SceneSemantics.SCENE_ROLE_WEB_CONTENT) {
            WebView web = new WebView(getContext());
            web.setBackgroundColor(Color.WHITE);
            installWebViewObservers(web);
            appliedWebSettings = -1;
            appliedWebTextZoom = -1;
            appliedWebUserAgent = "";
            appliedWebScriptSeq = 0;
            pendingWebScript = "";
            lastWebProgress = -1;
            webPageFinished = false;
            webPayloadLoaded = false;
            loadedWebPayload = "";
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
            texture.setOpaque(false);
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
                    if (guestSurfaceId != 0) {
                        int n = ++surfaceUpdateCount;
                        if (n <= 60 || n % 30 == 0) {
                            android.util.Log.i("NestVmSurface", "updated guest=" + guestSurfaceId + " n=" + n + " ts=" + surface.getTimestamp());
                        }
                    }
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
        if (content instanceof WebView) {
            applyWebViewNode(node);
        }
    }

    private void dispatchWebEvent(int type, String url, String extra, int progress) {
        dispatchWebEvent(type, url, extra, "", progress);
    }

    private void dispatchWebEvent(int type, String url, String extra, String extra2,
                                  int progress) {
        if (objectId == 0) return;
        NativeBridge.nativeDispatchWebViewEvent(objectId, type, url, extra, extra2, progress);
    }

    private void installWebViewObservers(WebView web) {
        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageStarted(WebView view, String url, Bitmap favicon) {
                webPageFinished = false;
                lastWebProgress = 0;
                dispatchWebEvent(1, url, "", 0);
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                webPageFinished = true;
                lastWebProgress = 100;
                dispatchWebEvent(2, url, "", 100);
                if (!pendingWebScript.isEmpty()) {
                    String script = pendingWebScript;
                    pendingWebScript = "";
                    view.evaluateJavascript(script, null);
                }
            }

            @Override
            public void onReceivedError(WebView view, WebResourceRequest request,
                                        WebResourceError error) {
                String url = request != null && request.getUrl() != null
                        ? request.getUrl().toString() : view.getUrl();
                String desc = error != null && error.getDescription() != null
                        ? error.getDescription().toString() : "";
                int code = error != null ? error.getErrorCode() : 0;
                dispatchWebEvent(5, url, desc, code);
            }
        });
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public void onProgressChanged(WebView view, int newProgress) {
                if (newProgress < 100 && newProgress / 10 == lastWebProgress / 10) return;
                lastWebProgress = newProgress;
                dispatchWebEvent(4, view.getUrl(), "", newProgress);
            }

            @Override
            public void onReceivedTitle(WebView view, String title) {
                dispatchWebEvent(3, view.getUrl(), title == null ? "" : title, 0);
            }

            @Override
            public boolean onJsAlert(WebView view, String url, String message,
                                     final JsResult result) {
                int token = WebViewDialogBridge.register(new WebViewDialogBridge.Result() {
                    @Override
                    public void confirm(String value) {
                        result.confirm();
                    }

                    @Override
                    public void cancel() {
                        result.cancel();
                    }
                });
                dispatchWebEvent(7, url, message == null ? "" : message, "", token);
                return true;
            }

            @Override
            public boolean onJsConfirm(WebView view, String url, String message,
                                       final JsResult result) {
                int token = WebViewDialogBridge.register(new WebViewDialogBridge.Result() {
                    @Override
                    public void confirm(String value) {
                        result.confirm();
                    }

                    @Override
                    public void cancel() {
                        result.cancel();
                    }
                });
                dispatchWebEvent(8, url, message == null ? "" : message, "", token);
                return true;
            }

            @Override
            public boolean onJsPrompt(WebView view, String url, String message,
                                      String defaultValue, final JsPromptResult result) {
                int token = WebViewDialogBridge.register(new WebViewDialogBridge.Result() {
                    @Override
                    public void confirm(String value) {
                        result.confirm(value == null ? "" : value);
                    }

                    @Override
                    public void cancel() {
                        result.cancel();
                    }
                });
                dispatchWebEvent(6, url, message == null ? "" : message,
                        defaultValue == null ? "" : defaultValue, token);
                return true;
            }
        });
    }

    private void applyWebViewNode(SceneNode node) {
        if (!(content instanceof WebView)) return;
        WebView web = (WebView) content;
        android.webkit.WebSettings settings = web.getSettings();
        int flags = node.webViewSettings();
        if (flags != appliedWebSettings) {
            settings.setJavaScriptEnabled((flags & 1) != 0);
            settings.setDomStorageEnabled((flags & 2) != 0);
            settings.setUseWideViewPort((flags & 4) != 0);
            settings.setLoadWithOverviewMode((flags & 8) != 0);
            settings.setSupportZoom((flags & 16) != 0);
            settings.setBuiltInZoomControls((flags & 16) != 0);
            settings.setLoadsImagesAutomatically((flags & 32) != 0);
            settings.setMediaPlaybackRequiresUserGesture((flags & 64) != 0);
            appliedWebSettings = flags;
        }
        int textZoom = node.webViewTextZoom();
        if (textZoom > 0 && textZoom != appliedWebTextZoom) {
            settings.setTextZoom(textZoom);
            appliedWebTextZoom = textZoom;
        }
        String userAgent = node.webViewUserAgent();
        if (!userAgent.isEmpty() && !userAgent.equals(appliedWebUserAgent)) {
            settings.setUserAgentString(userAgent);
            appliedWebUserAgent = userAgent;
        }
        String payload = node.text == null ? "" : node.text;
        if (!webPayloadLoaded || !payload.equals(loadedWebPayload)) {
            webPayloadLoaded = true;
            loadedWebPayload = payload;
            webPageFinished = false;
            pendingWebScript = "";
            lastWebProgress = -1;
            String trimmed = payload.trim();
            boolean isRemoteUrl = (trimmed.startsWith("http://") || trimmed.startsWith("https://"))
                    && !trimmed.contains("\n") && !trimmed.contains("<");
            if (isRemoteUrl) {
                // AOSP WebView.loadUrl(url) 与 loadData(html) 是两条语义：
                // 对 http(s) 地址按 URL 导航，而不是把地址字符串当 HTML 源码渲染。
                web.loadUrl(trimmed);
            } else {
                web.setInitialScale(100);
                web.loadDataWithBaseURL(null, payload, "text/html", "UTF-8", null);
            }
        }
        int scriptSeq = node.webViewScriptSeq();
        if (scriptSeq != appliedWebScriptSeq) {
            String script = node.webViewScript();
            appliedWebScriptSeq = scriptSeq;
            if (!script.isEmpty()) {
                if (webPageFinished) {
                    web.evaluateJavascript(script, null);
                } else {
                    pendingWebScript = script;
                }
            }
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
        android.util.Log.i("NestVmSurface", "register guest=" + guestSurfaceId + " w=" + texture.getWidth() + " h=" + texture.getHeight() + " hw=" + texture.isHardwareAccelerated() + " attached=" + texture.isAttachedToWindow() + " shown=" + texture.isShown());
        NativeBridge.nativeRegisterExternalSurface(guestSurfaceId, hostSurface);
    }

    private void releaseHostSurface() {
        int previousSurfaceId = guestSurfaceId;
        if (previousSurfaceId != 0) {
            int n = surfaceUpdateCount;
            int obj = objectId;
            android.util.Log.i("NestVmSurface", "release guest=" + previousSurfaceId + " object=" + obj + " updates=" + n);
        }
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
