package android.service.media;

/**
 * Guest 侧 android.service.media.MediaBrowserService（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaBrowserService extends android.app.Service {

    public static final java.lang.String SERVICE_INTERFACE = "android.media.browse.MediaBrowserService";

    public MediaBrowserService() {
    }

    public void onCreate() {
    }

    public android.os.IBinder onBind(android.content.Intent a0) {
        return null;
    }

    public void dump(java.io.FileDescriptor a0, java.io.PrintWriter a1, java.lang.String[] a2) {
    }

    public android.service.media.MediaBrowserService.BrowserRoot onGetRoot(java.lang.String a0, int a1, android.os.Bundle a2) {
        return null;
    }

    public void onLoadChildren(java.lang.String a0, android.service.media.MediaBrowserService.Result<java.util.List<android.media.browse.MediaBrowser.MediaItem>> a1) {
    }

    public void onLoadChildren(java.lang.String a0, android.service.media.MediaBrowserService.Result<java.util.List<android.media.browse.MediaBrowser.MediaItem>> a1, android.os.Bundle a2) {
    }

    public void onLoadItem(java.lang.String a0, android.service.media.MediaBrowserService.Result<android.media.browse.MediaBrowser.MediaItem> a1) {
    }

    public void setSessionToken(android.media.session.MediaSession.Token a0) {
    }

    public android.media.session.MediaSession.Token getSessionToken() {
        return null;
    }

    public android.os.Bundle getBrowserRootHints() {
        return null;
    }

    public android.media.session.MediaSessionManager.RemoteUserInfo getCurrentBrowserInfo() {
        return null;
    }

    public void notifyChildrenChanged(java.lang.String a0) {
    }

    public void notifyChildrenChanged(java.lang.String a0, android.os.Bundle a1) {
    }

    public final class BrowserRoot {

        public static final java.lang.String EXTRA_OFFLINE = "android.service.media.extra.OFFLINE";
        public static final java.lang.String EXTRA_RECENT = "android.service.media.extra.RECENT";
        public static final java.lang.String EXTRA_SUGGESTED = "android.service.media.extra.SUGGESTED";

        public BrowserRoot(java.lang.String a0, android.os.Bundle a1) {
        }

        public java.lang.String getRootId() {
            return null;
        }

        public android.os.Bundle getExtras() {
            return null;
        }
    }

    public class Result<T> {

        public Result(android.service.media.MediaBrowserService a0) {
        }

        public void sendResult(T a0) {
        }

        public void detach() {
        }
    }
}
