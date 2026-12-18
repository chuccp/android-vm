package android.media;

/**
 * Guest 侧 android.media.MediaRouter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaRouter {

    public static final int CALLBACK_FLAG_PERFORM_ACTIVE_SCAN = 1;
    public static final int CALLBACK_FLAG_UNFILTERED_EVENTS = 2;
    public static final int ROUTE_TYPE_LIVE_AUDIO = 1;
    public static final int ROUTE_TYPE_LIVE_VIDEO = 2;
    public static final int ROUTE_TYPE_USER = 8388608;

    public MediaRouter() {
    }

    public android.media.MediaRouter.RouteInfo getDefaultRoute() {
        return null;
    }

    public android.media.MediaRouter.RouteInfo getSelectedRoute(int a0) {
        return null;
    }

    public void addCallback(int a0, android.media.MediaRouter.Callback a1) {
    }

    public void addCallback(int a0, android.media.MediaRouter.Callback a1, int a2) {
    }

    public void removeCallback(android.media.MediaRouter.Callback a0) {
    }

    public void selectRoute(int a0, android.media.MediaRouter.RouteInfo a1) {
    }

    public void addUserRoute(android.media.MediaRouter.UserRouteInfo a0) {
    }

    public void removeUserRoute(android.media.MediaRouter.UserRouteInfo a0) {
    }

    public void clearUserRoutes() {
    }

    public int getCategoryCount() {
        return 0;
    }

    public android.media.MediaRouter.RouteCategory getCategoryAt(int a0) {
        return null;
    }

    public int getRouteCount() {
        return 0;
    }

    public android.media.MediaRouter.RouteInfo getRouteAt(int a0) {
        return null;
    }

    public android.media.MediaRouter.UserRouteInfo createUserRoute(android.media.MediaRouter.RouteCategory a0) {
        return null;
    }

    public android.media.MediaRouter.RouteCategory createRouteCategory(java.lang.CharSequence a0, boolean a1) {
        return null;
    }

    public android.media.MediaRouter.RouteCategory createRouteCategory(int a0, boolean a1) {
        return null;
    }

    public class Callback {

        public Callback() {
        }

        public void onRouteSelected(android.media.MediaRouter a0, int a1, android.media.MediaRouter.RouteInfo a2) {
        }

        public void onRouteUnselected(android.media.MediaRouter a0, int a1, android.media.MediaRouter.RouteInfo a2) {
        }

        public void onRouteAdded(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteRemoved(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteChanged(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteGrouped(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1, android.media.MediaRouter.RouteGroup a2, int a3) {
        }

        public void onRouteUngrouped(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1, android.media.MediaRouter.RouteGroup a2) {
        }

        public void onRouteVolumeChanged(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRoutePresentationDisplayChanged(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }
    }

    public class RouteCategory {

        public RouteCategory() {
        }

        public java.lang.CharSequence getName() {
            return null;
        }

        public java.lang.CharSequence getName(android.content.Context a0) {
            return null;
        }

        public java.util.List getRoutes(java.util.List a0) {
            return null;
        }

        public int getSupportedTypes() {
            return 0;
        }

        public boolean isGroupable() {
            return false;
        }

        public java.lang.String toString() {
            return null;
        }
    }

    public class RouteGroup extends android.media.MediaRouter.RouteInfo {

        public RouteGroup() {
        }

        public void addRoute(android.media.MediaRouter.RouteInfo a0) {
        }

        public void addRoute(android.media.MediaRouter.RouteInfo a0, int a1) {
        }

        public void removeRoute(android.media.MediaRouter.RouteInfo a0) {
        }

        public void removeRoute(int a0) {
        }

        public int getRouteCount() {
            return 0;
        }

        public android.media.MediaRouter.RouteInfo getRouteAt(int a0) {
            return null;
        }

        public void setIconDrawable(android.graphics.drawable.Drawable a0) {
        }

        public void setIconResource(int a0) {
        }

        public void requestSetVolume(int a0) {
        }

        public void requestUpdateVolume(int a0) {
        }

        public java.lang.String toString() {
            return null;
        }
    }

    public class RouteInfo {

        public static final int DEVICE_TYPE_BLUETOOTH = 3;
        public static final int DEVICE_TYPE_SPEAKER = 2;
        public static final int DEVICE_TYPE_TV = 1;
        public static final int DEVICE_TYPE_UNKNOWN = 0;
        public static final int PLAYBACK_TYPE_LOCAL = 0;
        public static final int PLAYBACK_TYPE_REMOTE = 1;
        public static final int PLAYBACK_VOLUME_FIXED = 0;
        public static final int PLAYBACK_VOLUME_VARIABLE = 1;

        public RouteInfo() {
        }

        public java.lang.CharSequence getName() {
            return null;
        }

        public java.lang.CharSequence getName(android.content.Context a0) {
            return null;
        }

        public java.lang.CharSequence getDescription() {
            return null;
        }

        public java.lang.CharSequence getStatus() {
            return null;
        }

        public int getSupportedTypes() {
            return 0;
        }

        public int getDeviceType() {
            return 0;
        }

        public android.media.MediaRouter.RouteGroup getGroup() {
            return null;
        }

        public android.media.MediaRouter.RouteCategory getCategory() {
            return null;
        }

        public android.graphics.drawable.Drawable getIconDrawable() {
            return null;
        }

        public void setTag(java.lang.Object a0) {
        }

        public java.lang.Object getTag() {
            return null;
        }

        public int getPlaybackType() {
            return 0;
        }

        public int getPlaybackStream() {
            return 0;
        }

        public int getVolume() {
            return 0;
        }

        public void requestSetVolume(int a0) {
        }

        public void requestUpdateVolume(int a0) {
        }

        public int getVolumeMax() {
            return 0;
        }

        public int getVolumeHandling() {
            return 0;
        }

        public android.view.Display getPresentationDisplay() {
            return null;
        }

        public boolean isEnabled() {
            return false;
        }

        public boolean isConnecting() {
            return false;
        }

        public java.lang.String toString() {
            return null;
        }
    }

    public class SimpleCallback extends android.media.MediaRouter.Callback {

        public SimpleCallback() {
        }

        public void onRouteSelected(android.media.MediaRouter a0, int a1, android.media.MediaRouter.RouteInfo a2) {
        }

        public void onRouteUnselected(android.media.MediaRouter a0, int a1, android.media.MediaRouter.RouteInfo a2) {
        }

        public void onRouteAdded(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteRemoved(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteChanged(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }

        public void onRouteGrouped(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1, android.media.MediaRouter.RouteGroup a2, int a3) {
        }

        public void onRouteUngrouped(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1, android.media.MediaRouter.RouteGroup a2) {
        }

        public void onRouteVolumeChanged(android.media.MediaRouter a0, android.media.MediaRouter.RouteInfo a1) {
        }
    }

    public class UserRouteInfo extends android.media.MediaRouter.RouteInfo {

        public UserRouteInfo() {
        }

        public void setName(java.lang.CharSequence a0) {
        }

        public void setName(int a0) {
        }

        public void setDescription(java.lang.CharSequence a0) {
        }

        public void setStatus(java.lang.CharSequence a0) {
        }

        public void setRemoteControlClient(android.media.RemoteControlClient a0) {
        }

        public android.media.RemoteControlClient getRemoteControlClient() {
            return null;
        }

        public void setIconDrawable(android.graphics.drawable.Drawable a0) {
        }

        public void setIconResource(int a0) {
        }

        public void setVolumeCallback(android.media.MediaRouter.VolumeCallback a0) {
        }

        public void setPlaybackType(int a0) {
        }

        public void setVolumeHandling(int a0) {
        }

        public void setVolume(int a0) {
        }

        public void requestSetVolume(int a0) {
        }

        public void requestUpdateVolume(int a0) {
        }

        public void setVolumeMax(int a0) {
        }

        public void setPlaybackStream(int a0) {
        }
    }

    public class VolumeCallback {

        public VolumeCallback() {
        }

        public void onVolumeUpdateRequest(android.media.MediaRouter.RouteInfo a0, int a1) {
        }

        public void onVolumeSetRequest(android.media.MediaRouter.RouteInfo a0, int a1) {
        }
    }
}
