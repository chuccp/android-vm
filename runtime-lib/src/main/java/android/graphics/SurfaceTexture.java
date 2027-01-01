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
    /** 已到达但尚未被 updateTexImage latch 的最新帧时间戳（AOSP 单槽缓冲语义）。 */
    private long pendingTimestamp;
    private boolean frameAvailable;
    private OnFrameAvailableListener listener;
    private android.graphics.Bitmap bitmap;
    private static final java.util.ArrayList<SurfaceTexture> sInstances =
            new java.util.ArrayList<>();

    public SurfaceTexture(int texName) {
        this.texName = texName;
        synchronized (sInstances) {
            sInstances.add(this);
        }
    }

    private native void nativeRegisterTexture();

    private native void nativeUpdateTexImage();

    private native boolean nativeConsumeFramePending();

    /**
     * 主线程帧循环调用：把生产端（EGL swap）提交的帧可用事件派发给注册的
     * OnFrameAvailableListener。AOSP 中无 Handler 时回调落在构造/设置监听器
     * 所在线程的 Looper；此处与主 UI 帧循环一致，避免跨线程直接执行 guest 方法。
     */
    public static void dispatchPendingFrameAvailable() {
        SurfaceTexture[] snapshot;
        synchronized (sInstances) {
            if (sInstances.isEmpty()) return;
            snapshot = sInstances.toArray(new SurfaceTexture[0]);
        }
        for (SurfaceTexture surfaceTexture : snapshot) {
            if (!surfaceTexture.nativeConsumeFramePending()) continue;
            surfaceTexture.pendingTimestamp = System.nanoTime();
            surfaceTexture.frameAvailable = true;
            OnFrameAvailableListener current = surfaceTexture.listener;
            if (current != null) current.onFrameAvailable(surfaceTexture);
        }
    }

    public int getTexName() {
        return texName;
    }

    public void setDefaultBufferSize(int width, int height) {
        bufferWidth = width;
        bufferHeight = height;
        if (width > 0 && height > 0
                && (bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height)) {
            bitmap = android.graphics.Bitmap.createBitmap(width, height,
                    android.graphics.Bitmap.Config.ARGB_8888);
        }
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
        nativeRegisterTexture();
    }

    /**
     * AOSP API 11+：取 4x4 列主序纹理变换矩阵。
     *
     * <p>GL 纹理坐标原点在左下角，而生产端写入缓冲区的首行是图像顶部；
     * SurfaceTexture 的标准变换矩阵执行一次 Y 翻转，使 (s,t) 采样到正确的像素。
     */
    public void getTransformMatrix(float[] mtx) {
        if (mtx == null || mtx.length < 16) {
            throw new IllegalArgumentException("mtx must be a float[16]");
        }
        for (int i = 0; i < 16; i++) mtx[i] = 0.0f;
        mtx[0] = 1.0f;
        mtx[5] = -1.0f;
        mtx[10] = 1.0f;
        mtx[13] = 1.0f;
        mtx[15] = 1.0f;
    }

    /**
     * AOSP 同形：把最新一帧绑定为当前纹理内容。
     *
     * <p>时间戳只在确实 latch 到新帧时更新；没有新帧时保持上一次的值，
     * 供调用方按时间戳变化判断是否还有未消费的帧（AOSP 语义）。
     */
    public void updateTexImage() {
        if (frameAvailable) {
            timestamp = pendingTimestamp;
            frameAvailable = false;
        }
        nativeUpdateTexImage();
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
        this.pendingTimestamp = System.nanoTime();
        this.frameAvailable = true;
        OnFrameAvailableListener current = listener;
        if (current != null) current.onFrameAvailable(this);
    }

    public long getTimestamp() {
        return timestamp;
    }

    public void release() {
        synchronized (sInstances) {
            sInstances.remove(this);
        }
        listener = null;
    }
}
