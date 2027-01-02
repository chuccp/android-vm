package android.content;

import android.content.res.Resources;
import android.content.res.XmlResourceParser;
import android.graphics.Rect;
import android.view.View;
import android.view.WindowInsets;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.UserHandle;
import android.view.Display;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Collection;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.function.IntConsumer;

/**
 * VmContext —— guest 侧上下文能力面（Context/Resources 的窄缝）。
 *
 * <p>能力按来源分两组：
 *
 * <p><b>① VM 提供</b>
 * <ul>
 *   <li>纯 guest Java：{@link #getResources}、{@link #dataDir}、{@link #subdir}
 *       —— 用哪份 Resources、app 私有目录路径怎么拼。</li>
 *   <li>native，语义仍属 VM：{@link #resolveString}、{@link #resolveDimension}、
 *       {@link #themeColorAttribute}。值来自 APK 资源表——APK 由 VM 自己解析并
 *       缓存（{@code android.content.res.VmResources}），不经宿主 ART，
 *       也不读宿主 Resources。</li>
 * </ul>
 *
 * <p><b>② 宿主提供</b>（只有宿主知道的值）
 * <ul>
 *   <li>{@link #density}、{@link #scaledDensity}、{@link #densityDpi}
 *       —— 显示密度取自宿主 display/window 口径。</li>
 * </ul>
 *
 * <p>native 方法在 LinkClass 时由 {@code BindVmContextMethods} 按描述符 +
 * 完整签名绑定。分组只说明来源：{@code Context}/{@code Resources} 的调用点
 * 不感知分组。本类不保存公开状态，也不持有宿主 jobject（基准 §12 第 6 条）。
 */
public final class VmContext {
    private static final Resources RESOURCES = new Resources();
    private static final String DATA_ROOT =
            "/data/user/0/com.nestvm.host/files/apps";

    private VmContext() {
    }

    // ============ ① VM 提供：guest Java 侧装配（无 native） ============

    /** guest 侧装配：优先 APK 资源对象，缺失回落空壳。 */
    public static Resources getResources(Context context) {
        Resources resources =
                android.content.res.VmResources.getAppResources(context);
        return resources == null ? RESOURCES : resources;
    }

    public static java.io.File dataDir(Context context) {
        String packageName = context.getPackageName();
        if (packageName == null || packageName.isEmpty()) {
            String className = context.getClass().getName();
            int dot = className.lastIndexOf('.');
            packageName = dot > 0 ? className.substring(0, dot) : "app";
        }
        return new java.io.File(DATA_ROOT, packageName);
    }

    public static java.io.File subdir(Context context, String name) {
        java.io.File dir = new java.io.File(dataDir(context), name);
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    // ========= ① VM 提供：native 绑定（VM 解析 APK 资源表后取值） =========

    /** @StringRes 解析成文本；失败返回 null。 */
    public static native CharSequence resolveString(Context context, int resId);

    /** @dimen 解析成 px；失败返回 0。 */
    public static native float resolveDimension(Context context, int resId);

    /** 主题属性解析成 ARGB；失败返回 0。 */
    public static native int themeColorAttribute(Context context, int attr);

    /** 主题布尔属性解析（如 windowLightStatusBar）；未解析时返回 fallback。 */
    public static native boolean themeBoolAttribute(Context context, int attr, boolean fallback);

    /** 主题 defStyleAttr 样式链中 textAppearance 的 bool 属性（如 textAllCaps）。 */
    public static native boolean themeStyleBoolAttribute(
            Context context, int defStyleAttr, int textAppearanceAttr,
            int boolAttr, boolean fallback);

    /** 主题 defStyleAttr 样式链中 textAppearance 的颜色属性（如 textColor）。 */
    public static native int themeStyleColorAttribute(
            Context context, int defStyleAttr, int textAppearanceAttr,
            int colorAttr, int fallback);

    /** 主题 defStyleAttr 样式链中的资源引用属性（如默认 background）。 */
    public static native int themeStyleResourceAttribute(
            Context context, int defStyleAttr, int attr, int fallback);

    /** Opens a compiled resource XML file for guest framework loaders. */
    public static native XmlResourceParser openXml(Resources resources, int resId);

    /** Drawable 资源当前状态的内容内距 [left, top, right, bottom]；无内距返回 null。 */
    public static native int[] drawablePadding(Context context, int resId);

    // ============ ② 宿主提供：native 绑定（宿主 display 密度） ============

    /** 宿主 display 密度（非 scaled）。 */
    public static native float density();

    /** 宿主 display 缩放密度（fontScale 已乘）。 */
    public static native float scaledDensity();

    /** 宿主 display densityDpi。 */
    public static native int densityDpi();

    /** 宿主 display xdpi / ydpi。 */
    public static native float xdpi();
    public static native float ydpi();

    /** guest 画布（内容根逻辑窗口）尺寸：DisplayMetrics 的像素宽高来源。 */
    public static native int widthPixels();
    public static native int heightPixels();

    /** 宿主当前 Configuration 的公开字段面（宿主系统计算，guest 同口径）。 */
    public static native int hostScreenLayout();
    public static native int hostUiMode();
    public static native int hostTouchscreen();
    public static native int hostKeyboard();
    public static native int hostKeyboardHidden();
    public static native int hostNavigation();
    public static native int hostNavigationHidden();

    /** 虚拟环境当前语言（宿主设置经 hostbridge locale.* 下发；空串表示未提供）。 */
    public static native String localeLanguage();
    public static native String localeCountry();
    /** 虚拟环境当前 script（宿主 locale.script；宿主未提供时为空串）。 */
    public static native String localeScript();

    /**
     * 应用自选 locale（Locale.setDefault 记录）：资源解析时，若某 Resources 的
     * Configuration 仍是设备 locale，则用应用 locale 参与 config 匹配（对齐直装）。
     */
    public static native void setAppLocale(String language, String script, String country);

    /**
     * 读取宿主真实系统属性（如 ro.opengles.version）。guest 侧 SystemProperties
     * 是内存表，拿不到宿主设备能力，这里走宿主 __system_property_get。
     */
    public static native String getSystemProperty(String key, String def);

    /** 宿主当前系统时区在指定时刻的 UTC 偏移（毫秒），用于对齐设备本地时间语义。 */
    public static native int timeZoneOffset(long millis);

    /** 宿主音频/蓝牙等快照字段（HostServiceSnapshot 投影，键名如 audio.* / bluetooth.*）；缺省 null。 */
    public static native String hostSnapshotString(String key);
    /** 宿主快照整数字段；缺省返回 fallback。 */
    public static native int hostSnapshotInt(String key, int fallback);

    /** 宿主 Telephony 快照字段（HostServiceSnapshot 的 telephony.* 投影）；缺省返回 null。 */
    public static native String hostTelephonyString(String key);
    /** 宿主 Telephony 整数快照字段；缺省返回 fallback。 */
    public static native int hostTelephonyInt(String key, int fallback);

    /** VM 网络信息（宿主设置/HostServiceSnapshot 经 hostbridge network.* 下发）。 */
    public static native String networkSsid();
    public static native String networkBssid();
    public static native String networkMacAddress();

    /** VM 位置信息（宿主设置页保存后经 hostbridge location.* 下发）。 */
    public static native boolean locationEnabled();
    public static native boolean locationHasFix();
    public static native String locationProvider();
    public static native double locationLatitude();
    public static native double locationLongitude();
    public static native double locationAltitude();
    public static native double locationAccuracy();
    public static native long locationTime();

    // ===== ③ 窗口 / 遍历能力（自 View.java 迁入；self 是 View，不是 Context）=====

    public static native void requestLayout(View view);

    /**
     * 消费宿主侧挂起的 requestLayout 脏标记（沿 ViewParent 链登记），
     * 供 View.measure 在 Java 侧 FORCE_LAYOUT 被陈旧标记吞掉时仍能进入
     * onMeasure；查询后清除该视图的登记。
     */
    public static native boolean takeLayoutRequested(View view);

    public static native void invalidate(View view);

    /**
     * AOSP View.invalidateViewProperty：仅位置/属性变化（offsetTopAndBottom 等）
     * 只重新合成，不重录该 View 的显示列表。
     */
    public static native void invalidateViewProperty(View view);

    /**
     * AOSP 显示列表语义：尺寸变化等需要重录 onDraw/dispatchDraw 的场合，
     * 把该 View 的显示列表标脏（不额外请求帧，调用方已在 traversal 流程内）。
     */
    public static native void invalidateDisplayList(View view);

    public static native void measure(View view, int widthSpec, int heightSpec);

    public static native boolean post(View view, Runnable action, long delayMillis,
                                      boolean animation);

    public static native boolean removeCallbacks(View view, Runnable action);

    public static native boolean requestFocus(View view, int direction,
                                              Rect previouslyFocusedRect);

    public static native void clearFocus();

    public static native boolean isFocused(View view);

    public static native boolean hasWindowFocus(View view);

    public static native void requestApplyInsets(View view);

    public static native WindowInsets getRootWindowInsets(View view);

    // ===== ④ 逐方法桥接：Context 的宿主/后端能力（转发到 Context 侧 intrinsic）=====

    /** Context.BindServiceFlags.of(long)：嵌套类 static factory 的桥接（无 Context 首参）。 */
    public static native Context.BindServiceFlags bindServiceFlagsOf(long flags);

    public static native boolean bindService(Context context, Intent intent, ServiceConnection connection, int flags);
    public static native int checkCallingOrSelfPermission(Context context, String permission);
    public static native int checkCallingOrSelfUriPermission(Context context, Uri uri, int modeFlags);
    public static native int checkCallingPermission(Context context, String permission);
    public static native int checkCallingUriPermission(Context context, Uri uri, int modeFlags);
    public static native int checkPermission(Context context, String permission, int pid, int uid);
    public static native int checkSelfPermission(Context context, String permission);
    public static native int checkUriPermission(Context context, Uri uri, int pid, int uid, int modeFlags);
    public static native int checkUriPermission(Context context, Uri uri, String readPermission, String writePermission, int pid, int uid, int modeFlags);
    public static native int checkContentUriPermissionFull(Context context, Uri uri, int pid, int uid, int modeFlags);
    public static native void clearWallpaper(Context context);
    public static native Context createConfigurationContext(Context context, Configuration overrideConfiguration);
    public static native Context createDeviceProtectedStorageContext(Context context);
    public static native Context createDisplayContext(Context context, Display display);
    public static native Context createContext(Context context, ContextParams params);
    public static native Context createContextForSplit(Context context, String splitName);
    public static native Context createWindowContext(Context context, Display display, int type, Bundle options);
    public static native Context createWindowContext(Context context, int type, Bundle options);
    public static native Context nativeCreateContext(Context context, String kind, String value);
    public static native Context createPackageContext(Context context, String packageName, int flags);
    public static native String[] databaseList(Context context);
    public static native boolean deleteDatabase(Context context, String name);
    public static native boolean deleteSharedPreferences(Context context, String name);
    public static native void enforceCallingOrSelfPermission(Context context, String permission, String message);
    public static native void enforceCallingOrSelfUriPermission(Context context, Uri uri, int modeFlags, String message);
    public static native void enforceCallingPermission(Context context, String permission, String message);
    public static native void enforceCallingUriPermission(Context context, Uri uri, int modeFlags, String message);
    public static native void enforcePermission(Context context, String permission, int pid, int uid, String message);
    public static native void enforceUriPermission(Context context, Uri uri, int pid, int uid, int modeFlags, String message);
    public static native void enforceUriPermission(Context context, Uri uri, String readPermission, String writePermission, int pid, int uid, int modeFlags, String message);
    public static native Context getApplicationContext(Context context);
    public static native ApplicationInfo getApplicationInfo(Context context);
    public static native AssetManager getAssets(Context context);
    public static native ContentResolver getContentResolver(Context context);
    public static native Display getDisplay(Context context);
    public static native Looper getMainLooper(Context context);
    public static native ContextParams getParams(Context context);
    public static native String getAttributionTag(Context context);
    public static native AttributionSource getAttributionSource(Context context);
    public static native int getDeviceId(Context context);
    public static native Context.BindServiceFlags getUpdateableFlags(Context context);
    public static native SharedPreferences getSharedPreferences(Context context, String name, int mode);
    public static native Resources.Theme getTheme(Context context);
    public static native Drawable getWallpaper(Context context);
    public static native int getWallpaperDesiredMinimumHeight(Context context);
    public static native int getWallpaperDesiredMinimumWidth(Context context);
    public static native void grantUriPermission(Context context, String toPackage, Uri uri, int modeFlags);
    public static native boolean isDeviceProtectedStorage(Context context);
    public static native boolean isRestricted(Context context);
    public static native boolean isUiContext(Context context);
    public static native boolean moveDatabaseFrom(Context context, Context sourceContext, String name);
    public static native boolean moveSharedPreferencesFrom(Context context, Context sourceContext, String name);
    public static native FileInputStream openFileInput(Context context, String name);
    public static native FileOutputStream openFileOutput(Context context, String name, int mode);
    public static native android.database.sqlite.SQLiteDatabase openOrCreateDatabase(Context context, String name, int mode, android.database.sqlite.SQLiteDatabase.CursorFactory factory);
    public static native android.database.sqlite.SQLiteDatabase openOrCreateDatabase(Context context, String name, int mode, android.database.sqlite.SQLiteDatabase.CursorFactory factory, android.database.DatabaseErrorHandler errorHandler);
    public static native Drawable peekWallpaper(Context context);
    public static native void registerComponentCallbacks(Context context, ComponentCallbacks callbacks);
    public static native Intent registerReceiver(Context context, BroadcastReceiver receiver, IntentFilter filter);
    public static native Intent registerReceiver(Context context, BroadcastReceiver receiver, IntentFilter filter, int flags);
    public static native Intent registerReceiver(Context context, BroadcastReceiver receiver, IntentFilter filter, String broadcastPermission, Handler scheduler);
    public static native Intent registerReceiver(Context context, BroadcastReceiver receiver, IntentFilter filter, String broadcastPermission, Handler scheduler, int flags);
    public static native void registerDeviceIdChangeListener(Context context, Executor executor, IntConsumer listener);
    public static native void rebindService(Context context, ServiceConnection connection, Context.BindServiceFlags flags);
    public static native void removeStickyBroadcast(Context context, Intent intent);
    public static native void removeStickyBroadcastAsUser(Context context, Intent intent, UserHandle user);
    public static native void revokeUriPermission(Context context, Uri uri, int modeFlags);
    public static native void revokeUriPermission(Context context, String targetPackage, Uri uri, int modeFlags);
    public static native void revokeSelfPermissionOnKill(Context context, String permission);
    public static native void revokeSelfPermissionsOnKill(Context context, Collection<String> permissions);
    public static native void sendBroadcast(Context context, Intent intent);
    public static native void sendBroadcast(Context context, Intent intent, String receiverPermission);
    public static native void sendBroadcast(Context context, Intent intent, String receiverPermission, Bundle options);
    public static native void sendBroadcastAsUser(Context context, Intent intent, UserHandle user);
    public static native void sendBroadcastAsUser(Context context, Intent intent, UserHandle user, String receiverPermission);
    public static native void sendOrderedBroadcast(Context context, Intent intent, String receiverPermission);
    public static native void sendOrderedBroadcast(Context context, Intent intent, String receiverPermission, Bundle options);
    public static native void sendOrderedBroadcast(Context context, Intent intent, String receiverPermission, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void sendOrderedBroadcast(Context context, Intent intent, String receiverPermission, Bundle options, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void sendOrderedBroadcast(Context context, Intent intent, String receiverPermission, String receiverAppOp, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void sendOrderedBroadcastAsUser(Context context, Intent intent, UserHandle user, String receiverPermission, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void sendStickyBroadcast(Context context, Intent intent);
    public static native void sendStickyBroadcast(Context context, Intent intent, Bundle options);
    public static native void sendStickyBroadcastAsUser(Context context, Intent intent, UserHandle user);
    public static native void sendStickyOrderedBroadcast(Context context, Intent intent, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void sendStickyOrderedBroadcastAsUser(Context context, Intent intent, UserHandle user, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras);
    public static native void setTheme(Context context, int resId);
    public static native void setWallpaper(Context context, Bitmap bitmap);
    public static native void setWallpaper(Context context, InputStream data);
    public static native void startActivities(Context context, Intent[] intents);
    public static native void startActivities(Context context, Intent[] intents, Bundle options);
    public static native void startActivity(Context context, Intent intent);
    public static native void startActivity(Context context, Intent intent, Bundle options);
    public static native boolean startInstrumentation(Context context, ComponentName className, String profileFile, Bundle arguments);
    public static native ComponentName startForegroundService(Context context, Intent service);
    public static native void startIntentSender(Context context, android.content.IntentSender intent, Intent fillInIntent, int flagsMask, int flagsValues, int extraFlags);
    public static native void startIntentSender(Context context, android.content.IntentSender intent, Intent fillInIntent, int flagsMask, int flagsValues, int extraFlags, Bundle options);
    public static native boolean stopService(Context context, Intent service);
    public static native void unbindService(Context context, ServiceConnection connection);
    public static native void unregisterComponentCallbacks(Context context, ComponentCallbacks callbacks);
    public static native void unregisterDeviceIdChangeListener(Context context, IntConsumer listener);
    public static native void unregisterReceiver(Context context, BroadcastReceiver receiver);
    public static native void updateServiceBindings(Context context, Collection<Context.UpdateBindingParams> params);
    public static native void updateServiceGroup(Context context, ServiceConnection connection, int group, int importance);
    public static native int getColor(Context context, int resId);
    public static native android.content.res.ColorStateList getColorStateList(Context context, int resId);
    public static native Drawable getDrawable(Context context, int resId);
}
