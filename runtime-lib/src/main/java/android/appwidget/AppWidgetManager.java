package android.appwidget;

import android.content.ComponentName;
import android.content.Context;
import android.os.Bundle;
import android.widget.RemoteViews;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public class AppWidgetManager {
    public static final String ACTION_APPWIDGET_UPDATE = "android.appwidget.action.APPWIDGET_UPDATE";
    public static final String ACTION_APPWIDGET_ENABLED = "android.appwidget.action.APPWIDGET_ENABLED";
    public static final String ACTION_APPWIDGET_DISABLED = "android.appwidget.action.APPWIDGET_DISABLED";
    public static final String ACTION_APPWIDGET_DELETED = "android.appwidget.action.APPWIDGET_DELETED";
    public static final String ACTION_APPWIDGET_OPTIONS_CHANGED = "android.appwidget.action.APPWIDGET_OPTIONS_CHANGED";
    public static final String ACTION_APPWIDGET_RESTORED = "android.appwidget.action.APPWIDGET_RESTORED";
    public static final String EXTRA_APPWIDGET_ID = "appWidgetId";
    public static final String EXTRA_APPWIDGET_IDS = "appWidgetIds";
    public static final String EXTRA_APPWIDGET_OLD_IDS = "appWidgetOldIds";
    public static final String EXTRA_APPWIDGET_OPTIONS = "appWidgetOptions";
    public static final int INVALID_APPWIDGET_ID = 0;
    public static final int OPTION_APPWIDGET_MIN_WIDTH = 0;
    public static final int OPTION_APPWIDGET_MIN_HEIGHT = 1;
    public static final int OPTION_APPWIDGET_MAX_WIDTH = 2;
    public static final int OPTION_APPWIDGET_MAX_HEIGHT = 3;

    private static final AppWidgetManager INSTANCE = new AppWidgetManager();
    private final Map<Integer, AppWidgetProviderInfo> mProviders = new HashMap<>();
    private final Map<Integer, Map<String, Object>> mOptions = new HashMap<>();

    private AppWidgetManager() {
    }

    public static AppWidgetManager getInstance(Context context) {
        return INSTANCE;
    }

    public int[] getAppWidgetIds(ComponentName provider) {
        List<Integer> ids = new ArrayList<>();
        if (provider != null) {
            for (Map.Entry<Integer, AppWidgetProviderInfo> e : mProviders.entrySet()) {
                if (e.getValue() != null && provider.equals(e.getValue().provider)) {
                    ids.add(e.getKey());
                }
            }
        }
        int[] out = new int[ids.size()];
        for (int i = 0; i < out.length; i++) out[i] = ids.get(i);
        return out;
    }

    public void updateAppWidget(int[] appWidgetIds, RemoteViews views) {
    }

    public void updateAppWidget(int appWidgetId, RemoteViews views) {
    }

    public void updateAppWidget(ComponentName provider, RemoteViews views) {
    }

    public AppWidgetProviderInfo getAppWidgetInfo(int appWidgetId) {
        return mProviders.get(appWidgetId);
    }

    public Bundle getAppWidgetOptions(int appWidgetId) {
        Map<String, Object> map = mOptions.get(appWidgetId);
        Bundle b = new Bundle();
        if (map != null) {
            for (Map.Entry<String, Object> e : map.entrySet()) {
                Object v = e.getValue();
                if (v instanceof Integer) b.putInt(e.getKey(), (Integer) v);
                else if (v instanceof Boolean) b.putBoolean(e.getKey(), (Boolean) v);
                else if (v instanceof String) b.putString(e.getKey(), (String) v);
                else if (v instanceof Long) b.putLong(e.getKey(), (Long) v);
            }
        }
        return b;
    }

    public void updateAppWidgetOptions(int appWidgetId, Bundle options) {
        Map<String, Object> map = mOptions.get(appWidgetId);
        if (map == null) {
            map = new HashMap<>();
            mOptions.put(appWidgetId, map);
        }
        if (options != null) {
            for (String key : options.keySet()) {
                Object v = options.get(key);
                if (v instanceof Integer || v instanceof Boolean || v instanceof String
                        || v instanceof Long) {
                    map.put(key, v);
                }
            }
        }
    }

    public boolean isRequestPinAppWidgetSupported() {
        return false;
    }

    public boolean requestPinAppWidget(ComponentName provider, Bundle extras,
                                       android.app.PendingIntent successCallback) {
        return false;
    }

    public List<AppWidgetProviderInfo> getInstalledProviders() {
        return new ArrayList<>();
    }

    public List<AppWidgetProviderInfo> getInstalledProvidersForProfile(
            android.os.UserHandle profile) {
        return new ArrayList<>();
    }

    public List<AppWidgetProviderInfo> getInstalledProvidersForPackage(
            String packageName, android.os.UserHandle profile) {
        return new ArrayList<>();
    }

    public int[] getAppWidgetIdsForHost(ComponentName host) {
        return new int[0];
    }

    public boolean bindAppWidgetIdIfAllowed(int appWidgetId, ComponentName provider) {
        return false;
    }
}
