package android.view;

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

    private final SurfaceTexture surfaceTexture;
    private boolean valid = true;
    private int width;
    private int height;

    /** AOSP 同形：由 SurfaceTexture 生产端构造。 */
    public Surface(SurfaceTexture surfaceTexture) {
        this.surfaceTexture = surfaceTexture;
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
        if (surfaceTexture != null) {
            surfaceTexture.setDefaultBufferSize(width, height);
        }
    }

    /** VM 无生产端：锁定面返回 null（AOSP 语义的"当前不可绘制"）。 */
    public Canvas lockCanvas(Rect dirty) {
        return null;
    }

    public Canvas lockHardwareCanvas() {
        return null;
    }

    public void unlockCanvasAndPost(Canvas canvas) {
        // 无真实缓冲：解锁即空操作，保持状态一致。
    }

    @Override
    public String toString() {
        return "Surface(valid=" + valid + ", " + width + "x" + height + ")";
    }
}
