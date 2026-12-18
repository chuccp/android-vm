package android.media;

/**
 * Guest 侧 android.media.Image（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Image implements java.lang.AutoCloseable {

    public Image() {
    }

    public int getFormat() {
        return 0;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public long getTimestamp() {
        return 0L;
    }

    public android.hardware.SyncFence getFence() {
        return null;
    }

    public android.hardware.HardwareBuffer getHardwareBuffer() {
        return null;
    }

    public void setTimestamp(long a0) {
    }

    public void setFence(android.hardware.SyncFence a0) {
    }

    public int getDataSpace() {
        return 0;
    }

    public void setDataSpace(int a0) {
    }

    public android.graphics.Rect getCropRect() {
        return null;
    }

    public void setCropRect(android.graphics.Rect a0) {
    }

    public android.media.Image.Plane[] getPlanes() {
        return null;
    }

    public void close() {
    }

    public class Plane {

        public Plane() {
        }

        public int getRowStride() {
            return 0;
        }

        public int getPixelStride() {
            return 0;
        }

        public java.nio.ByteBuffer getBuffer() {
            return null;
        }
    }
}
