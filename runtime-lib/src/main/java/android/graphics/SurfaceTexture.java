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

    private final int texName;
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
