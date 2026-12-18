package android.graphics;

/**
 * Guest 侧 android.graphics.YuvImage（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class YuvImage {

    public YuvImage() {
    }

    public YuvImage(byte[] a0, int a1, int a2, int a3, int[] a4) {
    }

    public YuvImage(byte[] a0, int a1, int a2, int a3, int[] a4, android.graphics.ColorSpace a5) {
    }

    public boolean compressToJpeg(android.graphics.Rect a0, int a1, java.io.OutputStream a2) {
        return false;
    }

    public boolean compressToJpegR(android.graphics.YuvImage a0, int a1, java.io.OutputStream a2) {
        return false;
    }

    public byte[] getYuvData() {
        return null;
    }

    public int getYuvFormat() {
        return 0;
    }

    public int[] getStrides() {
        return null;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public android.graphics.ColorSpace getColorSpace() {
        return null;
    }
}
