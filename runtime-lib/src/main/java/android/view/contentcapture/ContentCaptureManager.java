package android.view.contentcapture;

/**
 * android.view.contentcapture.ContentCaptureManager（AOSP 公开面补齐）。
 *
 * <p>Guest 内没有宿主内容捕获服务时按关闭态返回，允许应用正常查询与启动。
 */
public final class ContentCaptureManager {
    private static final ContentCaptureManager sInstance = new ContentCaptureManager();

    ContentCaptureManager() {
    }

    public static ContentCaptureManager getInstance() {
        return sInstance;
    }

    public boolean isContentCaptureEnabled() {
        return false;
    }

    public void setContentCaptureEnabled(boolean enabled) {
    }
}
