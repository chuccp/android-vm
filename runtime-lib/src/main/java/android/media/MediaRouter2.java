package android.media;

import android.content.Context;

import java.util.Collections;
import java.util.List;
import java.util.concurrent.Executor;

/**
 * Guest 侧 android.media.MediaRouter2（AOSP 公开面补齐）。
 *
 * <p>能力边界：承载 AOSP 公开签名与实例入口；VM 无系统媒体路由后端，
 * 注册回调不产生事件，路由列表为空，不伪造数据。
 */
public final class MediaRouter2 {

    private static MediaRouter2 sInstance;

    private final Context mContext;

    private MediaRouter2(Context context) {
        mContext = context.getApplicationContext();
    }

    public static MediaRouter2 getInstance(Context context) {
        if (context == null) {
            throw new NullPointerException("context");
        }
        synchronized (MediaRouter2.class) {
            if (sInstance == null) {
                sInstance = new MediaRouter2(context);
            }
            return sInstance;
        }
    }

    public void registerRouteCallback(Executor executor, RouteCallback routeCallback,
            RouteDiscoveryPreference preference) {
        if (executor == null) {
            throw new NullPointerException("executor");
        }
        if (routeCallback == null) {
            throw new NullPointerException("routeCallback");
        }
        if (preference == null) {
            throw new NullPointerException("preference");
        }
    }

    public void unregisterRouteCallback(RouteCallback routeCallback) {
        if (routeCallback == null) {
            throw new NullPointerException("routeCallback");
        }
    }

    public List<MediaRoute2Info> getRoutes() {
        return Collections.emptyList();
    }

    public MediaRoute2Info getSystemController() {
        return null;
    }

    public abstract static class RouteCallback {

        public void onRoutesAdded(List<MediaRoute2Info> routes) {
        }

        public void onRoutesRemoved(List<MediaRoute2Info> routes) {
        }

        public void onRoutesChanged(List<MediaRoute2Info> routes) {
        }

        public void onRouteSelected(MediaRoute2Info selectedRoute) {
        }

        public void onRouteUnselected(MediaRoute2Info selectedRoute, int reason) {
        }
    }
}