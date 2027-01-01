package android.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.util.AttributeSet;
import java.util.ArrayList;

/**
 * Guest 侧 android.view.SurfaceView。
 *
 * <p>持有真实的 SurfaceHolder 并在附着/布局/尺寸变化/分离时按 AOSP 顺序向已注册
 * 的 Callback 派发 surfaceCreated / surfaceChanged / surfaceDestroyed，供 Camera、
 * MediaPlayer、ZXing 等依赖 Surface 生命周期的组件使用。
 */
public class SurfaceView extends android.view.View {

    public static final int SURFACE_LIFECYCLE_DEFAULT = 0;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_ATTACHMENT = 2;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_VISIBILITY = 1;

    private static final long SURFACE_CREATE_DELAY_MS = 48L;

    private final Holder mHolder = new Holder();
    private boolean mSurfaceCreated;
    private boolean createScheduled;
    private SurfaceTexture mSurfaceTexture;
    private Surface mSurface;
    private int surfaceWidth;
    private int surfaceHeight;

    public SurfaceView(android.content.Context a0) {
        super(a0);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0, a1);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0, a1, a2);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0, a1, a2, a3);
    }

    public void setZOrderOnTop(boolean onTop) {
    }

    public void setZOrderMediaOverlay(boolean isMediaOverlay) {
    }

    public void setSecure(boolean isSecure) {
    }

    public android.view.SurfaceHolder getHolder() {
        return mHolder;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        updateSurface();
    }

    @Override
    protected void onDetachedFromWindow() {
        destroySurface();
        super.onDetachedFromWindow();
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        updateSurface();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        updateSurface();
    }

    @Override
    public void onWindowVisibilityChanged(int visibility) {
        if (visibility == VISIBLE) updateSurface();
    }

    private void updateSurface() {
        if (!isAttachedToWindow()) return;
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (mSurface == null) {
            mSurfaceTexture = new SurfaceTexture(0);
            mSurfaceTexture.setDefaultBufferSize(w, h);
            mSurface = new Surface(mSurfaceTexture);
            mSurface.setDefaultBufferSize(w, h);
            surfaceWidth = w;
            surfaceHeight = h;
            mHolder.mWidth = w;
            mHolder.mHeight = h;
        } else if (surfaceWidth != w || surfaceHeight != h) {
            surfaceWidth = w;
            surfaceHeight = h;
            if (mSurfaceTexture != null) mSurfaceTexture.setDefaultBufferSize(w, h);
            mSurface.setDefaultBufferSize(w, h);
            mHolder.mWidth = w;
            mHolder.mHeight = h;
            if (mSurfaceCreated) {
                mHolder.dispatchChanged(w, h);
            }
        }
        if (!mSurfaceCreated) scheduleSurfaceCreated();
    }

    /**
     * 与 TextureView 同一时序：先把 guest Surface 挂到 View 上，让场景快照
     * 把 guest_surface_id 下发给宿主注册真实 ANativeWindow，再回调
     * surfaceCreated/surfaceChanged，避免原生渲染端早到拿到空窗口。
     */
    private void scheduleSurfaceCreated() {
        if (createScheduled || mSurfaceCreated || mSurface == null) return;
        if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
        if (surfaceWidth <= 0 || surfaceHeight <= 0) return;
        createScheduled = true;
        postDelayed(new Runnable() {
            @Override
            public void run() {
                createScheduled = false;
                if (mSurfaceCreated || mSurface == null) return;
                if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
                if (surfaceWidth <= 0 || surfaceHeight <= 0) return;
                mSurfaceCreated = true;
                mHolder.mCreating = true;
                mHolder.dispatchCreated();
                mHolder.mCreating = false;
                mHolder.dispatchChanged(surfaceWidth, surfaceHeight);
            }
        }, SURFACE_CREATE_DELAY_MS);
    }

    private void destroySurface() {
        createScheduled = false;
        if (mSurfaceCreated) {
            mSurfaceCreated = false;
            mHolder.dispatchDestroyed();
        }
        if (mSurface != null) {
            mSurface.release();
            mSurface = null;
        }
        if (mSurfaceTexture != null) {
            mSurfaceTexture.release();
            mSurfaceTexture = null;
        }
        surfaceWidth = 0;
        surfaceHeight = 0;
    }

    public void setVisibility(int a0) {
        super.setVisibility(a0);
    }

    public void setAlpha(float a0) {
        super.setAlpha(a0);
    }

    public boolean onSetAlpha(int a0) {
        return false;
    }

    public void onMeasure(int a0, int a1) {
        super.onMeasure(a0, a1);
    }

    public boolean gatherTransparentRegion(android.graphics.Region a0) {
        return false;
    }

    public void draw(android.graphics.Canvas a0) {
        super.draw(a0);
    }

    public void dispatchDraw(android.graphics.Canvas a0) {
        super.dispatchDraw(a0);
    }

    private final class Holder implements SurfaceHolder {
        final ArrayList<Callback> mCallbacks = new ArrayList<>();
        boolean mCreating;
        int mWidth;
        int mHeight;
        int mFormat;

        @Override public void addCallback(Callback cb) {
            if (cb != null && !mCallbacks.contains(cb)) mCallbacks.add(cb);
        }

        @Override public void removeCallback(Callback cb) {
            mCallbacks.remove(cb);
        }

        @Override public boolean isCreating() { return mCreating; }

        @Override public void setType(int type) { }

        @Override public void setFixedSize(int width, int height) {
            mWidth = width;
            mHeight = height;
        }

        @Override public void setSizeFromLayout() { }

        @Override public void setFormat(int format) { mFormat = format; }

        @Override public void setKeepScreenOn(boolean screenOn) { }

        @Override public Canvas lockCanvas() {
            return mSurface != null ? mSurface.lockCanvas(null) : null;
        }

        @Override public Canvas lockCanvas(Rect dirty) {
            return mSurface != null ? mSurface.lockCanvas(dirty) : null;
        }

        @Override public Canvas lockHardwareCanvas() {
            return mSurface != null ? mSurface.lockHardwareCanvas() : null;
        }

        @Override public void unlockCanvasAndPost(Canvas canvas) {
            if (mSurface != null) mSurface.unlockCanvasAndPost(canvas);
        }

        @Override public Rect getSurfaceFrame() {
            return new Rect(0, 0, mWidth, mHeight);
        }

        @Override public Surface getSurface() { return mSurface; }

        void dispatchCreated() {
            for (Callback cb : new ArrayList<>(mCallbacks)) cb.surfaceCreated(this);
        }

        void dispatchChanged(int w, int h) {
            for (Callback cb : new ArrayList<>(mCallbacks)) cb.surfaceChanged(this, mFormat, w, h);
        }

        void dispatchDestroyed() {
            for (Callback cb : new ArrayList<>(mCallbacks)) cb.surfaceDestroyed(this);
        }
    }
}
