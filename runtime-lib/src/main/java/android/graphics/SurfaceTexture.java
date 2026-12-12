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

    /** VM 侧无帧提交：保持契约，不改变时间戳语义以外的行为。 */
    public void updateTexImage() {
    }

    public long getTimestamp() {
        return timestamp;
    }

    public void release() {
    }
}
