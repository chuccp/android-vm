package android.graphics;

/**
 * Guest 侧 android.graphics.BitmapRegionDecoder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class BitmapRegionDecoder {

    public BitmapRegionDecoder() {
    }

    public static android.graphics.BitmapRegionDecoder newInstance(byte[] a0, int a1, int a2, boolean a3) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(byte[] a0, int a1, int a2) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(java.io.FileDescriptor a0, boolean a1) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(android.os.ParcelFileDescriptor a0) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(java.io.InputStream a0, boolean a1) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(java.io.InputStream a0) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(java.lang.String a0, boolean a1) {
        return null;
    }

    public static android.graphics.BitmapRegionDecoder newInstance(java.lang.String a0) {
        return null;
    }

    public android.graphics.Bitmap decodeRegion(android.graphics.Rect a0, android.graphics.BitmapFactory.Options a1) {
        return null;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public void recycle() {
    }

    public boolean isRecycled() {
        return false;
    }

    public void finalize() {
    }
}
