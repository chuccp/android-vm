package com.nestvm.host.runtime;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.util.Log;
import android.view.View;
import android.widget.FrameLayout;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.SceneView;
import com.nestvm.host.scene.codec.SceneCodec;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.function.BooleanSupplier;

/**
 * Owns the single generic Guest Scene surface plus viewport/window scaling.
 * Session orchestration remains outside this class.
 */
public final class SurfaceHost {
    private static final String TAG = "NestVmUiBridge";

    // 与 NativeSetGuestWindowSize / NativeSetAppProcessWindowSize 的钳制口径一致。
    public static final int MIN_GUEST_WIDTH = 320;
    // 与物理屏幕常见宽度对齐（超过 2048 的 2K/2400 级面板不压缩 guest 布局）。
    public static final int MAX_GUEST_WIDTH = 4096;
    public static final int MIN_GUEST_HEIGHT = 480;
    public static final int MAX_GUEST_HEIGHT = 4096;

    public static int clampGuestWidth(int value) {
        return Math.max(MIN_GUEST_WIDTH, Math.min(value, MAX_GUEST_WIDTH));
    }

    public static int clampGuestHeight(int value) {
        return Math.max(MIN_GUEST_HEIGHT, Math.min(value, MAX_GUEST_HEIGHT));
    }

    public interface Listener {
        boolean canResize();

        void onFirstFrame();

        void onError(String message, Throwable error);
    }

    private final Activity activity;
    private final FrameLayout slot;
    private final BooleanSupplier landscape;
    private final Listener listener;
    private SceneView sceneView;
    private View root;
    private String apkPath;
    private int processId;
    private int windowWidth = 720;
    private int windowHeight = 1600;
    private int lastViewportWidth;
    private int lastViewportHeight;

    public SurfaceHost(Activity activity, FrameLayout slot, String apkPath,
                            BooleanSupplier landscape, Listener listener) {
        this.activity = activity;
        this.slot = slot;
        this.apkPath = apkPath;
        this.landscape = landscape;
        this.listener = listener;
    }

    public void setApkPath(String apkPath) {
        this.apkPath = apkPath;
        if (sceneView != null) sceneView.setApkPath(apkPath);
    }

    public void setProcessId(int processId) {
        this.processId = processId;
    }

    public void setWindowSize(int width, int height) {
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

    public int windowWidth() {
        return windowWidth;
    }

    public int windowHeight() {
        return windowHeight;
    }

    public boolean isAvailable() {
        return root != null && sceneView != null && sceneView.hasScene();
    }

    public View root() {
        return root;
    }

    public SceneView sceneView() {
        return sceneView;
    }

    public View findPopupAnchor(int guestId) {
        return sceneView == null ? null : sceneView.popupAnchor(guestId);
    }

    public boolean showIme() {
        return sceneView != null && sceneView.showIme();
    }

    public boolean hideIme() {
        return sceneView != null && sceneView.hideIme();
    }

    private boolean fullSceneRequestPending;
    public void requestFullScene() {
        if (fullSceneRequestPending) return;
        fullSceneRequestPending = true;
        try {
            if (processId > 0) {
                NativeBridge.nativeRequestAppProcessSnapshot(processId);
            } else {
                NativeBridge.nativeRequestUiSnapshot();
            }
        } catch (Throwable ignored) {
        }
    }

    public void showSurface(View content) {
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
            boolean firstLayout = lastViewportWidth == 0 || lastViewportHeight == 0;
            boolean windowMismatch = width != windowWidth || height != windowHeight;
            lastViewportWidth = width;
            lastViewportHeight = height;
            // 首次布局也要校正：会话按状态栏显示时的视口创建，guest 进入全屏
            // 隐藏状态栏后视口可能已经变大；只等“下一次变化”会永远保持旧尺寸，
            // 画面被居中/黑边或按旧宽高比排版。
            if ((viewportChanged || (firstLayout && windowMismatch))
                    && listener.canResize()) {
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

    /** 抓取当前前台 Guest 画面的缩略图，供宿主最近任务卡片预览；失败返回 null。 */
    public Bitmap capturePreview(int maxWidth) {
        SceneView view = sceneView;
        if (view == null || !isAvailable() || maxWidth <= 0) return null;
        int width = view.getWidth();
        int height = view.getHeight();
        if (width <= 0 || height <= 0) return null;
        try {
            float scale = Math.min(1f, maxWidth / (float) width);
            int outW = Math.max(1, Math.round(width * scale));
            int outH = Math.max(1, Math.round(height * scale));
            Bitmap bitmap = Bitmap.createBitmap(outW, outH, Bitmap.Config.ARGB_8888);
            Canvas canvas = new Canvas(bitmap);
            canvas.scale(outW / (float) width, outH / (float) height);
            view.draw(canvas);
            return bitmap;
        } catch (Throwable ignored) {
            return null;
        }
    }

    public void attachSnapshot() {
        try {
            byte[] envelope = NativeBridge.nativeGetViewSnapshot();
            if (envelope == null) return;
            if (envelope.length < 7 || (envelope[6] & 0xFF) != 1) {
                requestFullScene();
                return;
            }
            if (!installScene(envelope)) {
                listener.onError("首帧 Scene 解码失败", null);
            }
        } catch (Throwable error) {
            listener.onError("首帧 Scene 应用失败", error);
        }
    }

    public void applyFrames(byte[] blob) {
        if (blob == null || blob.length < 4) return;
        ByteBuffer buffer = ByteBuffer.wrap(blob).order(ByteOrder.LITTLE_ENDIAN);
        int count = buffer.getInt();
        if (count <= 0) return;
        // 先扫一遍帧头：full 基线会整树重置（SceneStore.commitFrame 直接换 revision），
        // 它之前的 patch 全部作废。宿主滞后时不必为已被覆盖的中间帧付出
        // 解码 + store 提交 + 控件同步 + 重绘的代价；patch 之间仍严格按序应用
        // （baseRevision 必须等于当前 revision，不能跳）。
        int[] offsets = new int[count];
        int[] lengths = new int[count];
        int valid = 0;
        int start = 0;
        for (int index = 0; index < count; index++) {
            if (buffer.remaining() < 4) break;
            int length = buffer.getInt();
            if (length <= 0 || length > buffer.remaining()) break;
            int offset = buffer.position();
            buffer.position(offset + length);
            offsets[valid] = offset;
            lengths[valid] = length;
            if (SceneCodec.frameKind(blob, offset, length) == SceneCodec.KIND_FULL) {
                start = valid;
            }
            valid++;
        }
        for (int index = start; index < valid; index++) {
            try {
                if (!installScene(blob, offsets[index], lengths[index])) {
                    Log.w(TAG, "scene frame rejected revision="
                            + SceneCodec.frameRevision(blob, offsets[index], lengths[index]));
                    // revision 失配后同批次后续 patch 必然同样失配：只请求一次全量
                    // 重基，不再逐帧解码。
                    requestFullScene();
                    break;
                }
            } catch (Throwable error) {
                Log.e(TAG, "session scene apply failed", error);
                listener.onError("Scene 帧应用失败", error);
                break;
            }
        }
    }

    private boolean installScene(byte[] envelope) {
        return installScene(envelope, 0, envelope == null ? 0 : envelope.length);
    }

    private boolean installScene(byte[] data, int offset, int length) {
        com.nestvm.host.scene.paint.SceneDrawableDecoder.setSpecMissListener(
                this::requestFullScene);
        com.nestvm.host.scene.codec.SceneResourcePayloads.setMissListener(
                this::requestFullScene);
        boolean first = sceneView == null;
        if (sceneView == null) {
            sceneView = new SceneView(activity);
            sceneView.setApkPath(apkPath);
        }
        boolean fullFrame = SceneCodec.frameKind(data, offset, length) == SceneCodec.KIND_FULL;
        if (!sceneView.setScene(data, offset, length)) return false;
        if (fullFrame) fullSceneRequestPending = false;
        if (root != sceneView) {
            root = sceneView;
            showSurface(sceneView);
        }
        if (first) listener.onFirstFrame();
        return true;
    }

    public void clear() {
        if (sceneView != null) {
            sceneView.clearScene();
            sceneView = null;
        }
        root = null;
        lastViewportWidth = 0;
        lastViewportHeight = 0;
        if (slot != null) slot.removeAllViews();
    }

    private void resizeForViewport(View view, int width, int height) {
        // guest 窗口与宿主视口 1:1（guest 密度已跟随宿主，缩放面不再需要）。
        int nextWidth = clampGuestWidth(width);
        int nextHeight = clampGuestHeight(height);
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
