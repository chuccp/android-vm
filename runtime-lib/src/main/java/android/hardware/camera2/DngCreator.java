package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.DngCreator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class DngCreator implements java.lang.AutoCloseable {

    public static final int MAX_THUMBNAIL_DIMENSION = 256;

    public DngCreator() {
    }

    public DngCreator(android.hardware.camera2.CameraCharacteristics a0, android.hardware.camera2.CaptureResult a1) {
    }

    public android.hardware.camera2.DngCreator setOrientation(int a0) {
        return null;
    }

    public android.hardware.camera2.DngCreator setThumbnail(android.graphics.Bitmap a0) {
        return null;
    }

    public android.hardware.camera2.DngCreator setThumbnail(android.media.Image a0) {
        return null;
    }

    public android.hardware.camera2.DngCreator setLocation(android.location.Location a0) {
        return null;
    }

    public android.hardware.camera2.DngCreator setDescription(java.lang.String a0) {
        return null;
    }

    public void writeInputStream(java.io.OutputStream a0, android.util.Size a1, java.io.InputStream a2, long a3) {
    }

    public void writeByteBuffer(java.io.OutputStream a0, android.util.Size a1, java.nio.ByteBuffer a2, long a3) {
    }

    public void writeImage(java.io.OutputStream a0, android.media.Image a1) {
    }

    public void close() {
    }

    public void finalize() {
    }
}
