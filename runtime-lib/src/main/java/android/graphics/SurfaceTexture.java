package android.graphics;

/**
 * Guest 侧 android.graphics.SurfaceTexture（lib owner）。
 *
 * <p>VM 里没有真实 GPU 纹理后端：这里只保留 AOSP 的公开面与状态（纹理名、缓冲尺寸、
 * 帧时间戳、监听器），不产生真实图像。真实表面能力走 surface 通道，不在此类里伪造。
 */
public class SurfaceTexture {

    /** AOSP 同形：帧可用回调。 */
    public interface OnFrameAvailableListener {
        void onFrameAvailable(SurfaceTexture surfaceTexture);
    }

    private int texName;
    private boolean attached = true;
    private int bufferWidth;
    private int bufferHeight;
    private long timestamp;
    private OnFrameAvailableListener listener;
    private android.graphics.Bitmap bitmap;

    public SurfaceTexture(int texName) {
        this.texName = texName;
    }

    public int getTexName() {
        return texName;
    }

    public void setDefaultBufferSize(int width, int height) {
        bufferWidth = width;
        bufferHeight = height;
    }

    public int getBufferWidth() {
        return bufferWidth;
    }

    public int getBufferHeight() {
        return bufferHeight;
    }

    public void setOnFrameAvailableListener(OnFrameAvailableListener listener) {
        this.listener = listener;
    }

    public OnFrameAvailableListener getOnFrameAvailableListener() {
        return listener;
    }

    /** AOSP API 11+：从当前 GL 上下文解绑纹理（本 VM 无真实 GL 上下文，仅更新状态）。 */
    public void detachFromGLContext() {
        attached = false;
    }

    /** AOSP API 11+：把纹理重新绑定到当前 GL 上下文。 */
    public void attachToGLContext(int texName) {
        this.texName = texName;
        attached = true;
    }

    /** AOSP API 11+：取 4x4 列主序纹理变换矩阵；无 GPU 采样时为单位矩阵。 */
    public void getTransformMatrix(float[] mtx) {
        if (mtx == null || mtx.length < 16) {
            throw new IllegalArgumentException("mtx must be a float[16]");
        }
        for (int i = 0; i < 16; i++) mtx[i] = 0.0f;
        mtx[0] = 1.0f;
        mtx[5] = 1.0f;
        mtx[10] = 1.0f;
        mtx[15] = 1.0f;
    }

    /** AOSP 同形：把最新一帧绑定为当前纹理内容（本 VM 无 GPU 纹理，状态面同步即可）。 */
    public void updateTexImage() {
        timestamp = System.nanoTime();
    }

    /** 最后一帧图像（由生产端 {@link android.view.Surface} 提交；无帧返回 null）。 */
    public android.graphics.Bitmap getBitmap() {
        return bitmap;
    }

    /**
     * 绑定生产端缓冲（不触发帧回调）：GPU 侧（EGL swap）直接往这块 Bitmap 回灌像素，
     * {@link #getBitmap()} 因此能读到真实内容。
     */
    public void attachBitmap(android.graphics.Bitmap frame) {
        this.bitmap = frame;
    }

    /**
     * 生产端提交一帧：更新图像与时间戳，并通知帧可用（AOSP 的
     * onFrameAvailable 语义）。
     */
    public void postBitmap(android.graphics.Bitmap frame) {
        this.bitmap = frame;
        this.timestamp = System.nanoTime();
        OnFrameAvailableListener current = listener;
        if (current != null) current.onFrameAvailable(this);
    }

    public long getTimestamp() {
        return timestamp;
    }

    public void release() {
    }
}
