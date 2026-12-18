package android.media;

/**
 * Guest 侧 android.media.ThumbnailUtils（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ThumbnailUtils {

    public static final int OPTIONS_RECYCLE_INPUT = 2;

    public ThumbnailUtils() {
    }

    public static android.graphics.Bitmap createAudioThumbnail(java.lang.String a0, int a1) {
        return null;
    }

    public static android.graphics.Bitmap createAudioThumbnail(java.io.File a0, android.util.Size a1, android.os.CancellationSignal a2) {
        return null;
    }

    public static android.graphics.Bitmap createImageThumbnail(java.lang.String a0, int a1) {
        return null;
    }

    public static android.graphics.Bitmap createImageThumbnail(java.io.File a0, android.util.Size a1, android.os.CancellationSignal a2) {
        return null;
    }

    public static android.graphics.Bitmap createVideoThumbnail(java.lang.String a0, int a1) {
        return null;
    }

    public static android.graphics.Bitmap createVideoThumbnail(java.io.File a0, android.util.Size a1, android.os.CancellationSignal a2) {
        return null;
    }

    public static android.graphics.Bitmap extractThumbnail(android.graphics.Bitmap a0, int a1, int a2) {
        return null;
    }

    public static android.graphics.Bitmap extractThumbnail(android.graphics.Bitmap a0, int a1, int a2, int a3) {
        return null;
    }
}
