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
 * 监听器回调入口、透明度与变换。VM 没有真实 GPU 表面后端，因此不产生帧、
 * 不返回像素（getBitmap/lockCanvas 返回 null），真实表面能力走 surface 通道。
 */
public class TextureView extends View {

    /** AOSP 同形：SurfaceTexture 生命周期回调。 */
    public interface SurfaceTextureListener {
        void onSurfaceTextureAvailable(SurfaceTexture surface, int width, int height);

        void onSurfaceTextureSizeChanged(SurfaceTexture surface, int width, int height);

        boolean onSurfaceTextureDestroyed(SurfaceTexture surface);

        void onSurfaceTextureUpdated(SurfaceTexture surface);
    }

    private SurfaceTextureListener listener;
    private SurfaceTexture surfaceTexture;
    private boolean available;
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
        // AOSP 同形：监听器就位即建立可用的 SurfaceTexture 并回调 available。
        if (listener != null && surfaceTexture == null) {
            surfaceTexture = new SurfaceTexture(0);
            available = true;
            listener.onSurfaceTextureAvailable(surfaceTexture, getWidth(), getHeight());
        }
    }

    public SurfaceTextureListener getSurfaceTextureListener() {
        return listener;
    }

    public SurfaceTexture getSurfaceTexture() {
        return surfaceTexture;
    }

    public void setSurfaceTexture(SurfaceTexture surfaceTexture) {
        this.surfaceTexture = surfaceTexture;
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
        return surfaceTexture != null ? surfaceTexture.getBitmap() : null;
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
}
