package android.media;

/**
 * Guest 侧 android.media.ImageReader（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ImageReader implements java.lang.AutoCloseable {

    public ImageReader() {
    }

    public static android.media.ImageReader newInstance(int a0, int a1, int a2, int a3) {
        return null;
    }

    public static android.media.ImageReader newInstance(int a0, int a1, int a2, int a3, long a4) {
        return null;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public int getImageFormat() {
        return 0;
    }

    public int getHardwareBufferFormat() {
        return 0;
    }

    public int getDataSpace() {
        return 0;
    }

    public int getMaxImages() {
        return 0;
    }

    public long getUsage() {
        return 0L;
    }

    public android.view.Surface getSurface() {
        return null;
    }

    public android.media.Image acquireLatestImage() {
        return null;
    }

    public android.media.Image acquireNextImage() {
        return null;
    }

    public void setOnImageAvailableListener(android.media.ImageReader.OnImageAvailableListener a0, android.os.Handler a1) {
    }

    public void close() {
    }

    public void discardFreeBuffers() {
    }

    public void finalize() {
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(int a0, int a1) {
        }

        public android.media.ImageReader.Builder setMaxImages(int a0) {
            return null;
        }

        public android.media.ImageReader.Builder setUsage(long a0) {
            return null;
        }

        public android.media.ImageReader.Builder setImageFormat(int a0) {
            return null;
        }

        public android.media.ImageReader.Builder setDefaultHardwareBufferFormat(int a0) {
            return null;
        }

        public android.media.ImageReader.Builder setDefaultDataSpace(int a0) {
            return null;
        }

        public android.media.ImageReader build() {
            return null;
        }
    }

    public interface OnImageAvailableListener {

        default void onImageAvailable(android.media.ImageReader a0) {
        }
    }
}
