package android.graphics;

/**
 * Guest 侧 android.graphics.ImageDecoder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ImageDecoder implements java.lang.AutoCloseable {

    public static final int ALLOCATOR_DEFAULT = 0;
    public static final int ALLOCATOR_HARDWARE = 3;
    public static final int ALLOCATOR_SHARED_MEMORY = 2;
    public static final int ALLOCATOR_SOFTWARE = 1;
    public static final int MEMORY_POLICY_DEFAULT = 1;
    public static final int MEMORY_POLICY_LOW_RAM = 0;

    public ImageDecoder() {
    }

    public void finalize() {
    }

    public static boolean isMimeTypeSupported(java.lang.String a0) {
        return false;
    }

    public static android.graphics.ImageDecoder.Source createSource(android.content.res.Resources a0, int a1) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(android.content.ContentResolver a0, android.net.Uri a1) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(android.content.res.AssetManager a0, java.lang.String a1) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(byte[] a0, int a1, int a2) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(byte[] a0) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(java.nio.ByteBuffer a0) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(java.io.File a0) {
        return null;
    }

    public static android.graphics.ImageDecoder.Source createSource(java.util.concurrent.Callable a0) {
        return null;
    }

    public void setTargetSize(int a0, int a1) {
    }

    public void setTargetSampleSize(int a0) {
    }

    public void setAllocator(int a0) {
    }

    public int getAllocator() {
        return 0;
    }

    public void setUnpremultipliedRequired(boolean a0) {
    }

    public boolean isUnpremultipliedRequired() {
        return false;
    }

    public void setPostProcessor(android.graphics.PostProcessor a0) {
    }

    public android.graphics.PostProcessor getPostProcessor() {
        return null;
    }

    public void setOnPartialImageListener(android.graphics.ImageDecoder.OnPartialImageListener a0) {
    }

    public android.graphics.ImageDecoder.OnPartialImageListener getOnPartialImageListener() {
        return null;
    }

    public void setCrop(android.graphics.Rect a0) {
    }

    public android.graphics.Rect getCrop() {
        return null;
    }

    public void setMutableRequired(boolean a0) {
    }

    public boolean isMutableRequired() {
        return false;
    }

    public void setMemorySizePolicy(int a0) {
    }

    public int getMemorySizePolicy() {
        return 0;
    }

    public void setDecodeAsAlphaMaskEnabled(boolean a0) {
    }

    public boolean isDecodeAsAlphaMaskEnabled() {
        return false;
    }

    public void setTargetColorSpace(android.graphics.ColorSpace a0) {
    }

    public void close() {
    }

    public static android.graphics.drawable.Drawable decodeDrawable(android.graphics.ImageDecoder.Source a0, android.graphics.ImageDecoder.OnHeaderDecodedListener a1) {
        return null;
    }

    public static android.graphics.drawable.Drawable decodeDrawable(android.graphics.ImageDecoder.Source a0) {
        return null;
    }

    public static android.graphics.Bitmap decodeBitmap(android.graphics.ImageDecoder.Source a0, android.graphics.ImageDecoder.OnHeaderDecodedListener a1) {
        return null;
    }

    public static android.graphics.Bitmap decodeBitmap(android.graphics.ImageDecoder.Source a0) {
        return null;
    }

    public final class DecodeException extends java.io.IOException {

        public static final int SOURCE_EXCEPTION = 1;
        public static final int SOURCE_INCOMPLETE = 2;
        public static final int SOURCE_MALFORMED_DATA = 3;

        public DecodeException() {
        }

        public int getError() {
            return 0;
        }

        public android.graphics.ImageDecoder.Source getSource() {
            return null;
        }
    }

    public class ImageInfo {

        public ImageInfo() {
        }

        public android.util.Size getSize() {
            return null;
        }

        public java.lang.String getMimeType() {
            return null;
        }

        public boolean isAnimated() {
            return false;
        }

        public android.graphics.ColorSpace getColorSpace() {
            return null;
        }
    }

    public interface OnHeaderDecodedListener {

        default void onHeaderDecoded(android.graphics.ImageDecoder a0, android.graphics.ImageDecoder.ImageInfo a1, android.graphics.ImageDecoder.Source a2) {
        }
    }

    public interface OnPartialImageListener {

        default boolean onPartialImage(android.graphics.ImageDecoder.DecodeException a0) {
            return false;
        }
    }

    public class Source {

        public Source() {
        }
    }
}
