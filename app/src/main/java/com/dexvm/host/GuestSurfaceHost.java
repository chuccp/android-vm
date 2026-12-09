package com.dexvm.host;

import android.app.Activity;
import android.util.Log;
import android.view.View;
import android.widget.FrameLayout;

import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.function.BooleanSupplier;

/**
 * Owns the host-side guest display: the materialized root, the UI envelope
 * stream, and viewport/window scaling. Session orchestration remains outside.
 */
final class GuestSurfaceHost {
    private static final String TAG = "DexVmUiBridge";

    interface Listener {
        boolean canResize();

        void onFirstFrame();

        void onError(String message, Throwable error);
    }

    // PopupMenuBridge is process-scoped and must not retain an Activity.
    private static volatile WeakReference<UiBridgeMaterializer> sPopupMaterializer;

    private final Activity activity;
    private final FrameLayout slot;
    private final BooleanSupplier landscape;
    private final Listener listener;
    private UiBridgeMaterializer materializer;
    private View root;
    private String apkPath;
    private int processId;
    private int windowWidth = 720;
    private int windowHeight = 1600;
    private int lastViewportWidth;
    private int lastViewportHeight;

    GuestSurfaceHost(Activity activity, FrameLayout slot, String apkPath,
                     BooleanSupplier landscape, Listener listener) {
        this.activity = activity;
        this.slot = slot;
        this.apkPath = apkPath;
        this.landscape = landscape;
        this.listener = listener;
    }

    void setApkPath(String apkPath) {
        this.apkPath = apkPath;
        if (materializer != null) materializer.setApkPath(apkPath);
    }

    void setProcessId(int processId) {
        this.processId = processId;
    }

    void setWindowSize(int width, int height) {
        windowWidth = width;
        windowHeight = height;
        try {
            if (processId > 0) {
                NativeBridge.nativeSetAppProcessWindowSize(processId, width, height);
            } else {
                NativeBridge.nativeSetGuestWindowSize(width, height);
            }
        } catch (Throwable ignored) {
        }
    }

    int windowWidth() {
        return windowWidth;
    }

    int windowHeight() {
        return windowHeight;
    }

    boolean isAvailable() {
        return root != null;
    }

    View root() {
        return root;
    }

    UiBridgeMaterializer materializer() {
        return materializer;
    }

    View findViewByGuestId(int guestId) {
        UiBridgeMaterializer current = materializer;
        return current == null ? null : current.findViewByGuestId(guestId);
    }

    void showSurface(View content) {
        if (slot == null || content == null) return;
        slot.removeAllViews();
        FrameLayout box = new FrameLayout(activity);
        box.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        slot.addView(box, new FrameLayout.LayoutParams(windowWidth, windowHeight));
        box.addOnLayoutChangeListener((view, left, top, right, bottom,
                                       oldLeft, oldTop, oldRight, oldBottom) -> {
            View viewport = (View) view.getParent();
            if (viewport == null) return;
            int width = viewport.getWidth();
            int height = viewport.getHeight();
            if (width <= 0 || height <= 0) return;
            boolean viewportChanged = lastViewportWidth > 0 && lastViewportHeight > 0
                    && (width != lastViewportWidth || height != lastViewportHeight);
            lastViewportWidth = width;
            lastViewportHeight = height;
            if (viewportChanged && listener.canResize()) {
                resizeForViewport(view, width, height);
            }
            view.setPivotX(0f);
            view.setPivotY(0f);
            float scale = Math.min(width / (float) windowWidth, height / (float) windowHeight);
            view.setScaleX(scale);
            view.setScaleY(scale);
            view.setTranslationX((width - windowWidth * scale) * 0.5f);
            view.setTranslationY((height - windowHeight * scale) * 0.5f);
        });
    }

    void attachSnapshot() {
        try {
            byte[] envelope = NativeBridge.nativeGetViewSnapshot();
            if (envelope == null) return;
            UiBridgeMaterializer next = new UiBridgeMaterializer(activity);
            next.setApkPath(apkPath);
            View nextRoot = next.apply(envelope);
            if (nextRoot != null) {
                installMaterializer(next, nextRoot);
            }
        } catch (Throwable error) {
            listener.onError("首帧物化失败", error);
        }
    }

    void applyFrames(byte[] blob) {
        ByteBuffer buffer = ByteBuffer.wrap(blob).order(ByteOrder.LITTLE_ENDIAN);
        int count = buffer.getInt();
        for (int index = 0; index < count; index++) {
            if (buffer.remaining() < 4) break;
            int length = buffer.getInt();
            if (length <= 0 || length > buffer.remaining()) break;
            byte[] envelope = new byte[length];
            buffer.get(envelope);
            try {
                applyEnvelope(envelope);
            } catch (Throwable error) {
                Log.e(TAG, "session frame apply failed", error);
                listener.onError("UI 帧应用失败", error);
            }
        }
    }

    void clear() {
        sPopupMaterializer = null;
        if (materializer != null) {
            materializer.close();
            materializer = null;
        }
        root = null;
        lastViewportWidth = 0;
        lastViewportHeight = 0;
        if (slot != null) slot.removeAllViews();
    }

    private void applyEnvelope(byte[] envelope) {
        if (envelope.length < 20) return;
        int kind = envelope[6] & 0xFF;
        if (materializer == null && kind == 2) {
            attachSnapshot();
            if (materializer == null) return;
        }
        if (materializer == null || kind == 1) {
            UiBridgeMaterializer next = new UiBridgeMaterializer(activity);
            next.setApkPath(apkPath);
            View nextRoot = next.apply(envelope);
            if (nextRoot != null) installMaterializer(next, nextRoot);
        } else {
            View nextRoot = materializer.apply(envelope);
            if (nextRoot != null && nextRoot != root) {
                root = nextRoot;
                showSurface(nextRoot);
            }
        }
    }

    private void installMaterializer(UiBridgeMaterializer next, View nextRoot) {
        boolean firstFrame = root == null;
        materializer = next;
        root = nextRoot;
        sPopupMaterializer = new WeakReference<>(next);
        showSurface(nextRoot);
        if (firstFrame) listener.onFirstFrame();
    }

    private void resizeForViewport(View view, int width, int height) {
        int nextWidth;
        int nextHeight;
        if (landscape.getAsBoolean()) {
            nextWidth = 1920;
            nextHeight = 1080;
        } else {
            float guestDensity = 2.0f;
            float hostDensity = activity.getResources().getDisplayMetrics().density;
            nextWidth = Math.round(width * guestDensity / hostDensity);
            int desiredHeight = Math.round(nextWidth * (float) height / width);
            nextHeight = Math.max(480, Math.min(desiredHeight, 2000));
        }
        if (nextWidth == windowWidth && nextHeight == windowHeight) return;
        windowWidth = nextWidth;
        windowHeight = nextHeight;
        try {
            if (processId > 0) {
                NativeBridge.nativeSetAppProcessWindowSize(
                        processId, windowWidth, windowHeight);
            } else {
                NativeBridge.nativeSetGuestWindowSize(windowWidth, windowHeight);
            }
        } catch (Throwable ignored) {
        }
        view.setLayoutParams(new FrameLayout.LayoutParams(windowWidth, windowHeight));
    }
}
