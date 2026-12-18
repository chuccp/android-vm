package android.media.projection;

/**
 * Guest 侧 android.media.projection.MediaProjectionManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaProjectionManager {

    public MediaProjectionManager() {
    }

    public android.content.Intent createScreenCaptureIntent() {
        return null;
    }

    public android.content.Intent createScreenCaptureIntent(android.media.projection.MediaProjectionConfig a0) {
        return null;
    }

    public android.media.projection.MediaProjection getMediaProjection(int a0, android.content.Intent a1) {
        return null;
    }
}
