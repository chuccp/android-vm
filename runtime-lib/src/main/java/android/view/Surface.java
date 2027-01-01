package android.view;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;

/**
 * Guest 侧 android.view.Surface（lib owner）。
 *
 * <p>VM 没有真实 GPU 生产端：这里保留 AOSP 公开面与状态（有效性、缓冲尺寸、
 * 与 SurfaceTexture 的绑定、画布锁定的入口），不冒领像素能力——锁画布返回
 * null，由调用方按既有降级路径处理（与 TextureView/SurfaceTexture 同型）。
 * 真实表面能力走 surface 通道，不在此类里伪造。
 */
public class Surface {

    private final SurfaceTexture mSurfaceTexture;
    private boolean valid = true;
    private int width;
    private int height;
    // 生产端缓冲：锁画布时给出，解锁时作为一帧提交给 SurfaceTexture。
    private Bitmap pendingBitmap;
    // GPU 回灌目标：名字是 C++ 契约（framework_gles 的 EglSwapBuffers 按
    // "mBitmap"/"mWidth"/"mHeight"/"mBuffer" 把 swap 后的像素写进这块位图）。
    private Bitmap mBitmap;

    /** AOSP 同形：由 SurfaceTexture 生产端构造。 */
    public Surface(SurfaceTexture mSurfaceTexture) {
        this.mSurfaceTexture = mSurfaceTexture;
        ensureFrameBitmap();
    }

    /** 按生产端缓冲尺寸建立回灌位图，并交给 SurfaceTexture 作为当前帧。 */
    private void ensureFrameBitmap() {
        int bufferWidth = width > 0 ? width
                : (mSurfaceTexture != null ? mSurfaceTexture.getBufferWidth() : 0);
        int bufferHeight = height > 0 ? height
                : (mSurfaceTexture != null ? mSurfaceTexture.getBufferHeight() : 0);
        if (bufferWidth <= 0 || bufferHeight <= 0) return;
        if (mBitmap != null && mBitmap.getWidth() == bufferWidth
                && mBitmap.getHeight() == bufferHeight) {
            return;
        }
        mBitmap = Bitmap.createBitmap(bufferWidth, bufferHeight, Bitmap.Config.ARGB_8888);
        if (mSurfaceTexture != null) mSurfaceTexture.attachBitmap(mBitmap);
    }

    public boolean isValid() {
        return valid;
    }

    public void release() {
        valid = false;
    }

    public int getWidth() {
        return width;
    }

    public int getHeight() {
        return height;
    }

    /** AOSP 同形：生产端默认缓冲尺寸（同步给 SurfaceTexture）。 */
    public void setDefaultBufferSize(int width, int height) {
        this.width = width;
        this.height = height;
        if (mSurfaceTexture != null) {
            mSurfaceTexture.setDefaultBufferSize(width, height);
        }
        ensureFrameBitmap();
    }

    /**
     * AOSP 同形：锁定生产端缓冲。缓冲尺寸取 setDefaultBufferSize 的值，未设置时
     * 回落到 SurfaceTexture 的缓冲尺寸；返回的 Canvas 画在这块 Bitmap 上。
     */
    public Canvas lockCanvas(Rect dirty) {
        if (!valid) return null;
        int bufferWidth = width > 0 ? width
                : (mSurfaceTexture != null ? mSurfaceTexture.getBufferWidth() : 0);
        int bufferHeight = height > 0 ? height
                : (mSurfaceTexture != null ? mSurfaceTexture.getBufferHeight() : 0);
        if (bufferWidth <= 0) bufferWidth = 1;
        if (bufferHeight <= 0) bufferHeight = 1;
        if (pendingBitmap == null || pendingBitmap.getWidth() != bufferWidth
                || pendingBitmap.getHeight() != bufferHeight) {
            pendingBitmap = Bitmap.createBitmap(bufferWidth, bufferHeight, Bitmap.Config.ARGB_8888);
        }
        return new Canvas(pendingBitmap);
    }

    /** AOSP API 30+：向合成器建议帧率（VM 无真实合成器，接受请求不改状态）。 */
    public void setFrameRate(float frameRate, int compatibility) {
    }

    /** AOSP API 31+：带变更策略的帧率建议。 */
    public void setFrameRate(float frameRate, int compatibility, int changeFrameRateStrategy) {
    }

    public Canvas lockHardwareCanvas() {
        return lockCanvas(null);
    }

    /** AOSP 同形：把锁定的画布内容作为一帧提交，并通知帧可用。 */
    public void unlockCanvasAndPost(Canvas canvas) {
        if (!valid || pendingBitmap == null) return;
        if (mSurfaceTexture != null) mSurfaceTexture.postBitmap(pendingBitmap);
    }

    /** AOSP Parcelable：Surface 的 contents 描述恒为 0。 */
    public int describeContents() {
        return 0;
    }

    @Override
    public String toString() {
        return "Surface(valid=" + valid + ", " + width + "x" + height + ")";
    }

    public class OutOfResourcesException extends java.lang.RuntimeException {


        public OutOfResourcesException() {
        }

        public OutOfResourcesException(java.lang.String a0) {
        }
    }
}
