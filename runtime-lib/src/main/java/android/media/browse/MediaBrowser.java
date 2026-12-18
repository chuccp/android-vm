package android.media.browse;

/**
 * Guest 侧 android.media.browse.MediaBrowser（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaBrowser {

    public static final java.lang.String EXTRA_PAGE = "android.media.browse.extra.PAGE";
    public static final java.lang.String EXTRA_PAGE_SIZE = "android.media.browse.extra.PAGE_SIZE";

    public MediaBrowser() {
    }

    public MediaBrowser(android.content.Context a0, android.content.ComponentName a1, android.media.browse.MediaBrowser.ConnectionCallback a2, android.os.Bundle a3) {
    }

    public void connect() {
    }

    public void disconnect() {
    }

    public boolean isConnected() {
        return false;
    }

    public android.content.ComponentName getServiceComponent() {
        return null;
    }

    public java.lang.String getRoot() {
        return null;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public android.media.session.MediaSession.Token getSessionToken() {
        return null;
    }

    public void subscribe(java.lang.String a0, android.media.browse.MediaBrowser.SubscriptionCallback a1) {
    }

    public void subscribe(java.lang.String a0, android.os.Bundle a1, android.media.browse.MediaBrowser.SubscriptionCallback a2) {
    }

    public void unsubscribe(java.lang.String a0) {
    }

    public void unsubscribe(java.lang.String a0, android.media.browse.MediaBrowser.SubscriptionCallback a1) {
    }

    public void getItem(java.lang.String a0, android.media.browse.MediaBrowser.ItemCallback a1) {
    }

    public class ConnectionCallback {

        public ConnectionCallback() {
        }

        public void onConnected() {
        }

        public void onConnectionSuspended() {
        }

        public void onConnectionFailed() {
        }
    }

    public class ItemCallback {

        public ItemCallback() {
        }

        public void onItemLoaded(android.media.browse.MediaBrowser.MediaItem a0) {
        }

        public void onError(java.lang.String a0) {
        }
    }

    public class MediaItem implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int FLAG_BROWSABLE = 1;
        public static final int FLAG_PLAYABLE = 2;

        public MediaItem() {
        }

        public MediaItem(android.media.MediaDescription a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public java.lang.String toString() {
            return null;
        }

        public int getFlags() {
            return 0;
        }

        public boolean isBrowsable() {
            return false;
        }

        public boolean isPlayable() {
            return false;
        }

        public android.media.MediaDescription getDescription() {
            return null;
        }

        public java.lang.String getMediaId() {
            return null;
        }
    }

    public class SubscriptionCallback {

        public SubscriptionCallback() {
        }

        public void onChildrenLoaded(java.lang.String a0, java.util.List a1) {
        }

        public void onChildrenLoaded(java.lang.String a0, java.util.List a1, android.os.Bundle a2) {
        }

        public void onError(java.lang.String a0) {
        }

        public void onError(java.lang.String a0, android.os.Bundle a1) {
        }
    }
}
