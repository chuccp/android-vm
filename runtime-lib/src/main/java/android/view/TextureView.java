package android.view;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.util.AttributeSet;

/**
 * Guest 侧 android.view.TextureView（lib owner）。
 *
 * <p>按 AOSP 公开面提供纹理显示的 View 语义：SurfaceTexture 持有、可用性状态、
 * 监听器回调入口、透明度与变换。真实表面能力走宿主 surface 通道：宿主侧为
 * 该 View 建立 TextureView 覆盖层并注册 ANativeWindow，guest 原生库（EGL/GLES）
 * 的绘制结果直接输出到宿主 TextureView。
 */
public class TextureView extends View {

    /** AOSP 同形：SurfaceTexture 生命周期回调。 */
    public interface SurfaceTextureListener {
        void onSurfaceTextureAvailable(SurfaceTexture surface, int width, int height);

        void onSurfaceTextureSizeChanged(SurfaceTexture surface, int width, int height);

        boolean onSurfaceTextureDestroyed(SurfaceTexture surface);

        void onSurfaceTextureUpdated(SurfaceTexture surface);
    }

    private static final long SURFACE_AVAILABLE_DELAY_MS = 48L;
    private static final long SURFACE_AVAILABLE_RETRY_MS = 16L;
    private static final int SURFACE_AVAILABLE_MAX_RETRIES = 60;

    private SurfaceTextureListener listener;
    private SurfaceTexture mSurfaceTexture;
    private Surface mSurface;
    private boolean available;
    private boolean createScheduled;
    private int availableRetries;
    private int surfaceWidth;
    private int surfaceHeight;
    private boolean opaque = true;
    private Matrix transform = new Matrix();

    public TextureView(Context context) {
        super(context);
    }

    public TextureView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TextureView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TextureView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setSurfaceTextureListener(SurfaceTextureListener listener) {
        this.listener = listener;
        if (listener == null) return;
        ensureSurface();
        scheduleAvailable();
    }

    public SurfaceTextureListener getSurfaceTextureListener() {
        return listener;
    }

    public SurfaceTexture getSurfaceTexture() {
        return mSurfaceTexture;
    }

    public void setSurfaceTexture(SurfaceTexture surfaceTexture) {
        this.mSurfaceTexture = surfaceTexture;
        if (surfaceTexture != null) {
            this.surfaceWidth = getWidth();
            this.surfaceHeight = getHeight();
            if (surfaceWidth > 0 && surfaceHeight > 0) {
                surfaceTexture.setDefaultBufferSize(surfaceWidth, surfaceHeight);
            }
            this.mSurface = new Surface(surfaceTexture);
        } else {
            this.mSurface = null;
        }
        this.available = surfaceTexture != null;
    }

    public boolean isAvailable() {
        return available;
    }

    public void setOpaque(boolean opaque) {
        this.opaque = opaque;
    }

    public boolean isOpaque() {
        return opaque;
    }

    public Bitmap getBitmap() {
        return mSurfaceTexture != null ? mSurfaceTexture.getBitmap() : null;
    }

    public Bitmap getBitmap(int width, int height) {
        return getBitmap();
    }

    public Canvas lockCanvas() {
        return null;
    }

    public Canvas lockCanvas(Rect dirty) {
        return null;
    }

    public void unlockCanvasAndPost(Canvas canvas) {
    }

    public void setTransform(Matrix transform) {
        if (transform != null) this.transform = transform;
    }

    public Matrix getTransform(Matrix outTransform) {
        return outTransform == null ? transform : outTransform;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        ensureSurface();
        scheduleAvailable();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        createScheduled = false;
        availableRetries = 0;
        if (available && mSurfaceTexture != null && listener != null) {
            listener.onSurfaceTextureDestroyed(mSurfaceTexture);
        }
        if (mSurface != null) {
            mSurface.release();
            mSurface = null;
        }
        mSurfaceTexture = null;
        available = false;
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        super.onLayout(changed, left, top, right, bottom);
        int w = right - left;
        int h = bottom - top;
        if (w == surfaceWidth && h == surfaceHeight) return;
        surfaceWidth = w;
        surfaceHeight = h;
        ensureSurface();
        if (mSurfaceTexture != null && w > 0 && h > 0) {
            mSurfaceTexture.setDefaultBufferSize(w, h);
            if (mSurface != null) mSurface.setDefaultBufferSize(w, h);
            if (available && listener != null) {
                listener.onSurfaceTextureSizeChanged(mSurfaceTexture, w, h);
            }
        }
        scheduleAvailable();
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        if (visibility == VISIBLE) {
            ensureSurface();
            scheduleAvailable();
        }
    }

    /**
     * 建立 GPU 生产端 Surface/SurfaceTexture。只要 View 已挂接且有尺寸就创建
     * （与直装一致：TextureView 的 Surface 在挂接后即可存在），这样场景快照
     * 能把稳定的 SurfaceTexture id 下发给宿主，提前注册宿主 ANativeWindow。
     */
    private void ensureSurface() {
        if (mSurfaceTexture != null) return;
        if (!isAttachedToWindow()) return;
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;
        surfaceWidth = w;
        surfaceHeight = h;
        mSurfaceTexture = new SurfaceTexture(0);
        mSurfaceTexture.setDefaultBufferSize(w, h);
        mSurface = new Surface(mSurfaceTexture);
    }

    /**
     * AOSP 语义：监听器回调 available 需要等 View 可见且有有效尺寸。
     * 宿主 Surface 覆盖层在下一帧场景快照后完成注册，这里延后一个很小的
     * 窗口再回调，保证 guest 收到 available 时 ANativeWindow 已经就绪。
     */
    private void scheduleAvailable() {
        if (listener == null || available || mSurfaceTexture == null) return;
        if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
        if (getWidth() <= 0 || getHeight() <= 0) return;
        if (createScheduled) return;
        createScheduled = true;
        availableRetries = 0;
        postAvailableAttempt(SURFACE_AVAILABLE_DELAY_MS);
    }

    private void postAvailableAttempt(long delayMs) {
        postDelayed(new Runnable() {
            @Override
            public void run() {
                createScheduled = false;
                if (listener == null || mSurfaceTexture == null || available) return;
                if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
                if (getWidth() <= 0 || getHeight() <= 0) return;
                // 宿主 SurfaceHostView 通过下一帧场景快照异步创建 TextureView
                // 并注册 ANativeWindow；在注册完成前不要回调 available，否则
                // native EGL（PAG/视频等）会拿到空窗口并永久失败。
                if (!VmHostView.isExternalSurfaceReady(mSurfaceTexture) &&
                        availableRetries < SURFACE_AVAILABLE_MAX_RETRIES) {
                    availableRetries++;
                    createScheduled = true;
                    postAvailableAttempt(SURFACE_AVAILABLE_RETRY_MS);
                    return;
                }
                deliverAvailable();
            }
        }, delayMs);
    }

    private void deliverAvailable() {
        if (listener == null || mSurfaceTexture == null || available) return;
        if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
        int w = getWidth();
        int h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (surfaceWidth != w || surfaceHeight != h) {
            surfaceWidth = w;
            surfaceHeight = h;
            mSurfaceTexture.setDefaultBufferSize(w, h);
        }
        available = true;
        listener.onSurfaceTextureAvailable(mSurfaceTexture, w, h);
    }
}