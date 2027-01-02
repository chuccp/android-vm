package android.content;

import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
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

public abstract class Context {
    private PackageManager mPackageManager;
    public static final String ACCESSIBILITY_SERVICE = "accessibility";
    public static final String ACCOUNT_SERVICE = "account";
    public static final String ACTIVITY_SERVICE = "activity";
    public static final String ADVANCED_PROTECTION_SERVICE =
            "advanced_protection";
    public static final String ALARM_SERVICE = "alarm";
    public static final String APPWIDGET_SERVICE = "appwidget";
    public static final String APP_FUNCTION_SERVICE = "app_function";
    public static final String APP_OPS_SERVICE = "appops";
    public static final String APP_SEARCH_SERVICE = "app_search";
    public static final String AUDIO_SERVICE = "audio";
    public static final String AUTOFILL_SERVICE = "autofill";
    public static final String BATTERY_SERVICE = "batterymanager";
    public static final String BIOMETRIC_SERVICE = "biometric";
    public static final String BLOB_STORE_SERVICE = "blob_store";
    public static final String BLUETOOTH_SERVICE = "bluetooth";
    public static final String BUGREPORT_SERVICE = "bugreport";
    public static final String CAMERA_SERVICE = "camera";
    public static final String CAPTIONING_SERVICE = "captioning";
    public static final String CARRIER_CONFIG_SERVICE = "carrier_config";
    public static final String CHOOSER_SERVICE = "chooser";
    public static final String CLIPBOARD_SERVICE = "clipboard";
    public static final String COMPANION_DEVICE_SERVICE = "companiondevice";
    public static final String CONNECTIVITY_DIAGNOSTICS_SERVICE =
            "connectivity_diagnostics";
    public static final String CONNECTIVITY_SERVICE = "connectivity";
    public static final String CONSUMER_IR_SERVICE = "consumer_ir";
    public static final String CONTACT_KEYS_SERVICE = "contact_keys";
    public static final String CREDENTIAL_SERVICE = "credential";
    public static final String CROSS_PROFILE_APPS_SERVICE = "crossprofileapps";
    public static final String DEVICE_LOCK_SERVICE = "device_lock";
    public static final String DEVICE_POLICY_SERVICE = "device_policy";
    public static final String DISPLAY_HASH_SERVICE = "display_hash";
    public static final String DISPLAY_SERVICE = "display";
    public static final String DOMAIN_VERIFICATION_SERVICE =
            "domain_verification";
    public static final String DOWNLOAD_SERVICE = "download";
    public static final String DROPBOX_SERVICE = "dropbox";
    public static final String EUICC_SERVICE = "euicc";
    public static final String FILE_INTEGRITY_SERVICE = "file_integrity";
    public static final String FILE_SERVICE = "file";
    public static final String FINGERPRINT_SERVICE = "fingerprint";
    public static final String GAME_SERVICE = "game";
    public static final String GRAMMATICAL_INFLECTION_SERVICE =
            "grammatical_inflection";
    public static final String HARDWARE_PROPERTIES_SERVICE =
            "hardware_properties";
    public static final String HEALTHCONNECT_SERVICE = "healthconnect";
    public static final String INPUT_METHOD_SERVICE = "input_method";
    public static final String INPUT_SERVICE = "input";
    public static final String IPSEC_SERVICE = "ipsec";
    public static final String JOB_SCHEDULER_SERVICE = "jobscheduler";
    public static final String KEYGUARD_SERVICE = "keyguard";
    public static final String KEYSTORE_SERVICE = "keystore";
    public static final String LAUNCHER_APPS_SERVICE = "launcherapps";
    public static final String LAYOUT_INFLATER_SERVICE = "layout_inflater";
    public static final String LOCALE_SERVICE = "locale";
    public static final String LOCATION_SERVICE = "location";
    public static final String MEDIA_COMMUNICATION_SERVICE =
            "media_communication";
    public static final String MEDIA_METRICS_SERVICE = "media_metrics";
    public static final String MEDIA_PROJECTION_SERVICE = "media_projection";
    public static final String MEDIA_QUALITY_SERVICE = "media_quality";
    public static final String MEDIA_ROUTER_SERVICE = "media_router";
    public static final String MEDIA_SESSION_SERVICE = "media_session";
    public static final String MIDI_SERVICE = "midi";
    public static final String NETWORK_STATS_SERVICE = "netstats";
    public static final String NFC_SERVICE = "nfc";
    public static final String NOTIFICATION_SERVICE = "notification";
    public static final String NPU_SERVICE = "npu";
    public static final String NSD_SERVICE = "servicediscovery";
    public static final String OVERLAY_SERVICE = "overlay";
    public static final String PCC_SANDBOX_SERVICE = "pcc_sandbox";
    public static final String PEOPLE_SERVICE = "people";
    public static final String PERFORMANCE_HINT_SERVICE = "performance_hint";
    public static final String PERSISTENT_DATA_BLOCK_SERVICE =
            "persistent_data_block";
    public static final String POWER_SERVICE = "power";
    public static final String PRINT_SERVICE = "print";
    public static final String PROFILING_SERVICE = "profiling";
    public static final String RESTRICTIONS_SERVICE = "restrictions";
    public static final String ROLE_SERVICE = "role";
    public static final String SATELLITE_SERVICE = "satellite";
    public static final String SEARCH_SERVICE = "search";
    public static final String SECURITY_STATE_SERVICE = "security_state";
    public static final String SENSOR_SERVICE = "sensor";
    public static final String SERIAL_SERVICE = "serial";
    public static final String SHORTCUT_SERVICE = "shortcut";
    public static final String STATUS_BAR_SERVICE = "statusbar";
    public static final String CONTENT_CAPTURE_MANAGER_SERVICE = "content_capture";
    public static final String STORAGE_SERVICE = "storage";
    public static final String STORAGE_STATS_SERVICE = "storagestats";
    public static final String SYSTEM_HEALTH_SERVICE = "systemhealth";
    public static final String TELECOM_SERVICE = "telecom";
    public static final String TELEPHONY_IMS_SERVICE = "telephony_ims";
    public static final String TELEPHONY_PHONE_NUMBER_SERVICE =
            "telephony_phone_number";
    public static final String TELEPHONY_SERVICE = "phone";
    public static final String TELEPHONY_SUBSCRIPTION_SERVICE =
            "telephony_subscription_service";
    public static final String TETHERING_SERVICE = "tethering";
    public static final String TEXT_CLASSIFICATION_SERVICE =
            "textclassification";
    public static final String TEXT_SERVICES_MANAGER_SERVICE = "textservices";
    public static final String TV_AD_SERVICE = "tv_ad";
    public static final String TV_INPUT_SERVICE = "tv_input";
    public static final String TV_INTERACTIVE_APP_SERVICE =
            "tv_interactive_app";
    public static final String UI_MODE_SERVICE = "uimode";
    public static final String USAGE_STATS_SERVICE = "usagestats";
    public static final String USB_SERVICE = "usb";
    public static final String USER_SERVICE = "user";
    public static final String VIBRATOR_MANAGER_SERVICE = "vibrator_manager";
    public static final String VIBRATOR_SERVICE = "vibrator";
    public static final String VIRTUAL_DEVICE_SERVICE = "virtualdevice";
    public static final String VPN_MANAGEMENT_SERVICE = "vpn_management";
    public static final String WALLPAPER_SERVICE = "wallpaper";
    public static final String WEB_APP_SERVICE = "web_app";
    public static final String WIFI_AWARE_SERVICE = "wifiaware";
    public static final String WIFI_P2P_SERVICE = "wifip2p";
    public static final String WIFI_RTT_RANGING_SERVICE = "wifirtt";
    public static final String WIFI_SERVICE = "wifi";
    public static final String WINDOW_SERVICE = "window";

    public static final int BIND_AUTO_CREATE = 1;
    public static final int BIND_DEBUG_UNBIND = 2;
    public static final int BIND_NOT_FOREGROUND = 4;
    public static final int BIND_ABOVE_CLIENT = 8;
    public static final int BIND_ALLOW_OOM_MANAGEMENT = 16;
    public static final int BIND_WAIVE_PRIORITY = 32;
    public static final int BIND_IMPORTANT = 64;
    public static final int BIND_ADJUST_WITH_ACTIVITY = 128;
    public static final int BIND_NOT_PERCEPTIBLE = 256;
    public static final int BIND_ALLOW_ACTIVITY_STARTS = 512;
    public static final int BIND_INCLUDE_CAPABILITIES = 4096;
    public static final int BIND_SHARED_ISOLATED_PROCESS = 8192;
    public static final int BIND_PACKAGE_ISOLATED_PROCESS = 16384;
    public static final int BIND_EXTERNAL_SERVICE = 0x80000000;
    public static final long BIND_EXTERNAL_SERVICE_LONG =
            0x4000000000000000L;

    public static final int CONTEXT_INCLUDE_CODE = 1;
    public static final int CONTEXT_IGNORE_SECURITY = 2;
    public static final int CONTEXT_RESTRICTED = 4;

    public static final int MODE_PRIVATE = 0;
    public static final int MODE_WORLD_READABLE = 1;
    public static final int MODE_WORLD_WRITEABLE = 2;
    public static final int MODE_MULTI_PROCESS = 4;
    public static final int MODE_ENABLE_WRITE_AHEAD_LOGGING = 8;
    public static final int MODE_NO_LOCALIZED_COLLATORS = 16;
    public static final int MODE_APPEND = 32768;

    public static final int RECEIVER_VISIBLE_TO_INSTANT_APPS = 1;
    public static final int RECEIVER_EXPORTED = 2;
    public static final int RECEIVER_NOT_EXPORTED = 4;

    public static final int DEVICE_ID_DEFAULT = 0;
    public static final int DEVICE_ID_INVALID = -1;

    public static final class BindServiceFlags {
        private final long value;

        private BindServiceFlags(long value) {
            this.value = value;
        }

        public static BindServiceFlags of(long flags) {
            return VmContext.bindServiceFlagsOf(flags);
        }
    }

    public static final class UpdateBindingParams {
        private ServiceConnection connection;
        private BindServiceFlags flags;

        private UpdateBindingParams() {
        }

        public ServiceConnection getConnection() {
            return connection;
        }

        public BindServiceFlags getFlags() {
            return flags;
        }

        public boolean isRebind() {
            return flags != null;
        }

        public boolean isUnbind() {
            return flags == null;
        }

        public void setRebind(BindServiceFlags flags) {
            this.flags = flags;
        }

        public void setUnbind() {
            this.flags = null;
        }
    }

    public Context() {
    }

    public boolean bindService(Intent intent, ServiceConnection connection, int flags) {
        return VmContext.bindService(this, intent, connection, flags);
    }

    public boolean bindService(
            Intent intent,
            int flags,
            Executor executor,
            ServiceConnection connection) {
        return bindService(intent, connection, flags);
    }

    public boolean bindIsolatedService(
            Intent intent,
            int flags,
            String instanceName,
            Executor executor,
            ServiceConnection connection) {
        return bindService(intent, connection, flags);
    }

    public boolean bindIsolatedService(
            Intent intent,
            BindServiceFlags flags,
            String instanceName,
            Executor executor,
            ServiceConnection connection) {
        return bindService(intent, connection, 0);
    }

    public boolean bindService(
            Intent intent,
            BindServiceFlags flags,
            Executor executor,
            ServiceConnection connection) {
        return bindService(intent, connection, 0);
    }

    public boolean bindService(
            Intent intent,
            ServiceConnection connection,
            BindServiceFlags flags) {
        return bindService(intent, connection, 0);
    }

    public boolean bindServiceAsUser(
            Intent intent,
            ServiceConnection connection,
            int flags,
            UserHandle user) {
        return bindService(intent, connection, flags);
    }

    public boolean bindServiceAsUser(
            Intent intent,
            ServiceConnection connection,
            BindServiceFlags flags,
            UserHandle user) {
        return bindService(intent, connection, 0);
    }

    public int checkCallingOrSelfPermission(String permission) {
        return VmContext.checkCallingOrSelfPermission(this, permission);
    }

    public int checkCallingOrSelfUriPermission(Uri uri, int modeFlags) {
        return VmContext.checkCallingOrSelfUriPermission(this, uri, modeFlags);
    }

    public int[] checkCallingOrSelfUriPermissions(
            List<Uri> uris,
            int modeFlags) {
        int[] result = new int[uris.size()];
        for (int index = 0; index < result.length; index++) {
            result[index] = checkCallingOrSelfUriPermission(
                    uris.get(index),
                    modeFlags);
        }
        return result;
    }

    public int checkCallingPermission(String permission) {
        return VmContext.checkCallingPermission(this, permission);
    }

    public int checkCallingUriPermission(Uri uri, int modeFlags) {
        return VmContext.checkCallingUriPermission(this, uri, modeFlags);
    }

    public int[] checkCallingUriPermissions(
            List<Uri> uris,
            int modeFlags) {
        int[] result = new int[uris.size()];
        for (int index = 0; index < result.length; index++) {
            result[index] = checkCallingUriPermission(
                    uris.get(index),
                    modeFlags);
        }
        return result;
    }

    public int checkPermission(String permission, int pid, int uid) {
        return VmContext.checkPermission(this, permission, pid, uid);
    }

    public int checkSelfPermission(String permission) {
        return VmContext.checkSelfPermission(this, permission);
    }

    public int checkUriPermission(Uri uri, int pid, int uid, int modeFlags) {
        return VmContext.checkUriPermission(this, uri, pid, uid, modeFlags);
    }

    public int checkUriPermission(Uri uri, String readPermission, String writePermission, int pid, int uid, int modeFlags) {
        return VmContext.checkUriPermission(this, uri, readPermission, writePermission, pid, uid, modeFlags);
    }

    public int checkContentUriPermissionFull(Uri uri, int pid, int uid, int modeFlags) {
        return VmContext.checkContentUriPermissionFull(this, uri, pid, uid, modeFlags);
    }

    public int[] checkUriPermissions(
            List<Uri> uris,
            int pid,
            int uid,
            int modeFlags) {
        int[] result = new int[uris.size()];
        for (int index = 0; index < result.length; index++) {
            result[index] = checkUriPermission(
                    uris.get(index),
                    pid,
                    uid,
                    modeFlags);
        }
        return result;
    }

    public void clearWallpaper() throws IOException {
        VmContext.clearWallpaper(this);
    }

    public Context createAttributionContext(String attributionTag) {
        return nativeCreateContext("attribution", attributionTag);
    }

    public Context createConfigurationContext(Configuration overrideConfiguration) {
        return VmContext.createConfigurationContext(this, overrideConfiguration);
    }

    public Context createDeviceProtectedStorageContext() {
        return VmContext.createDeviceProtectedStorageContext(this);
    }

    public Context createDisplayContext(Display display) {
        return VmContext.createDisplayContext(this, display);
    }

    public Context createContext(ContextParams params) {
        return VmContext.createContext(this, params);
    }

    public Context createContextForSplit(String splitName) throws PackageManager.NameNotFoundException {
        return VmContext.createContextForSplit(this, splitName);
    }

    public Context createDeviceContext(int deviceId) {
        return nativeCreateContext("device", Integer.toString(deviceId));
    }

    public Context createWindowContext(Display display, int type, Bundle options) {
        return VmContext.createWindowContext(this, display, type, options);
    }

    public Context createWindowContext(int type, Bundle options) {
        return VmContext.createWindowContext(this, type, options);
    }

    protected Context nativeCreateContext(String kind, String value) {
        return VmContext.nativeCreateContext(this, kind, value);
    }

    public Context createPackageContext(String packageName, int flags) throws PackageManager.NameNotFoundException {
        return VmContext.createPackageContext(this, packageName, flags);
    }

    public String[] databaseList() {
        return VmContext.databaseList(this);
    }

    public boolean deleteDatabase(String name) {
        return VmContext.deleteDatabase(this, name);
    }

    public boolean deleteFile(String name) {
        File file = getFileStreamPath(name);
        return file.exists() && file.delete();
    }

    public boolean deleteSharedPreferences(String name) {
        return VmContext.deleteSharedPreferences(this, name);
    }

    public void enforceCallingOrSelfPermission(String permission, String message) {
        VmContext.enforceCallingOrSelfPermission(this, permission, message);
    }

    public void enforceCallingOrSelfUriPermission(Uri uri, int modeFlags, String message) {
        VmContext.enforceCallingOrSelfUriPermission(this, uri, modeFlags, message);
    }

    public void enforceCallingPermission(String permission, String message) {
        VmContext.enforceCallingPermission(this, permission, message);
    }

    public void enforceCallingUriPermission(Uri uri, int modeFlags, String message) {
        VmContext.enforceCallingUriPermission(this, uri, modeFlags, message);
    }

    public void enforcePermission(String permission, int pid, int uid, String message) {
        VmContext.enforcePermission(this, permission, pid, uid, message);
    }

    public void enforceUriPermission(Uri uri, int pid, int uid, int modeFlags, String message) {
        VmContext.enforceUriPermission(this, uri, pid, uid, modeFlags, message);
    }

    public void enforceUriPermission(Uri uri, String readPermission, String writePermission, int pid, int uid, int modeFlags, String message) {
        VmContext.enforceUriPermission(this, uri, readPermission, writePermission, pid, uid, modeFlags, message);
    }

    public String[] fileList() {
        return getFilesDir().list();
    }

    public Context getApplicationContext() {
        return VmContext.getApplicationContext(this);
    }

    public ApplicationInfo getApplicationInfo() {
        return VmContext.getApplicationInfo(this);
    }

    public AssetManager getAssets() {
        return VmContext.getAssets(this);
    }

    public File getCacheDir() {
        return ensureDir(new File(getDataDir(), "cache"));
    }

    public ClassLoader getClassLoader() {
        return VmClassLoader.get();
    }

    public File getCodeCacheDir() {
        return ensureDir(new File(getDataDir(), "code_cache"));
    }

    public ContentResolver getContentResolver() {
        return VmContext.getContentResolver(this);
    }

    public File getDataDir() {
        return VmContext.dataDir(this);
    }

    public File getDatabasePath(String name) {
        return new File(ensureDir(new File(getDataDir(), "databases")), name);
    }

    public File getDir(String name, int mode) {
        return ensureDir(new File(getDataDir(), "app_" + name));
    }

    public Display getDisplay() {
        return VmContext.getDisplay(this);
    }

    public File getExternalCacheDir() {
        return ensureDir(new File(getDataDir(), "external/cache"));
    }

    public File[] getExternalCacheDirs() {
        return new File[]{getExternalCacheDir()};
    }

    public File getExternalFilesDir(String type) {
        File root = ensureDir(new File(getDataDir(), "external/files"));
        return type == null ? root : ensureDir(new File(root, type));
    }

    public File[] getExternalFilesDirs(String type) {
        return new File[]{getExternalFilesDir(type)};
    }

    public File[] getExternalMediaDirs() {
        return new File[]{ensureDir(new File(getDataDir(), "external/media"))};
    }

    public File getFileStreamPath(String name) {
        return new File(getFilesDir(), name);
    }

    public File getFilesDir() {
        return ensureDir(new File(getDataDir(), "files"));
    }

    public Looper getMainLooper() {
        return VmContext.getMainLooper(this);
    }

    public File getNoBackupFilesDir() {
        return ensureDir(new File(getDataDir(), "no_backup"));
    }

    public File getObbDir() {
        return ensureDir(new File(getDataDir(), "obb"));
    }

    public File[] getObbDirs() {
        return new File[]{getObbDir()};
    }

    public String getPackageCodePath() {
        ApplicationInfo info = getApplicationInfo();
        if (info != null && info.sourceDir != null) return info.sourceDir;
        return "/data/app/" + getPackageName() + "/base.apk";
    }

    public PackageManager getPackageManager() {
        if (mPackageManager == null) mPackageManager = new PackageManager();
        return mPackageManager;
    }

    public String getPackageName() {
        return VmIdentity.packageName();
    }

    public String getPackageResourcePath() {
        return getPackageCodePath();
    }

    public ContextParams getParams() {
        return VmContext.getParams(this);
    }

    public Resources getResources() {
        return VmContext.getResources(this);
    }

    public String getAttributionTag() {
        return VmContext.getAttributionTag(this);
    }

    public AttributionSource getAttributionSource() {
        return VmContext.getAttributionSource(this);
    }

    public int getDeviceId() {
        return VmContext.getDeviceId(this);
    }

    public Executor getMainExecutor() {
        return command -> new Handler(getMainLooper()).post(command);
    }

    public String getOpPackageName() {
        return getPackageName();
    }

    public BindServiceFlags getUpdateableFlags() {
        return VmContext.getUpdateableFlags(this);
    }

    public SharedPreferences getSharedPreferences(String name, int mode) {
        return VmContext.getSharedPreferences(this, name, mode);
    }

    public String getString(int resId) {
        return getResources().getString(resId);
    }

    public String getString(int resId, Object... formatArgs) {
        String pattern = getString(resId);
        return formatArgs == null || formatArgs.length == 0
                ? pattern : String.format(pattern, formatArgs);
    }

    public Object getSystemService(String name) {
        if (ACCESSIBILITY_SERVICE.equals(name)) {
            return android.view.accessibility.AccessibilityManager.getInstance(this);
        }
        if (WINDOW_SERVICE.equals(name)) {
            return VmServices.getWindowManager();
        }
        if (AUDIO_SERVICE.equals(name)) {
            return VmServices.getAudioManager();
        }
        if (INPUT_METHOD_SERVICE.equals(name)) {
            return android.view.inputmethod.InputMethodManager.getInstance();
        }
        if (LOCATION_SERVICE.equals(name)) {
            return android.location.LocationManager.getInstance();
        }
        if (AUTOFILL_SERVICE.equals(name)) {
            return android.view.autofill.AutofillManager.getInstance();
        }
        if (POWER_SERVICE.equals(name)) {
            return sPowerManager;
        }
        if (ACTIVITY_SERVICE.equals(name)) {
            return sActivityManager;
        }
        if (ALARM_SERVICE.equals(name)) {
            return sAlarmManager;
        }
        if (KEYGUARD_SERVICE.equals(name)) {
            return sKeyguardManager;
        }
        if (NOTIFICATION_SERVICE.equals(name)) {
            return sNotificationManager;
        }
        if (USER_SERVICE.equals(name)) {
            return sUserManager;
        }
        if (STATUS_BAR_SERVICE.equals(name)) {
            return android.app.StatusBarManager.getInstance();
        }
        if (CONTENT_CAPTURE_MANAGER_SERVICE.equals(name)) {
            return android.view.contentcapture.ContentCaptureManager.getInstance();
        }
        if (CROSS_PROFILE_APPS_SERVICE.equals(name)) {
            return android.content.pm.CrossProfileApps.getInstance();
        }
        if (GAME_SERVICE.equals(name)) {
            return android.app.GameManager.getInstance();
        }
        if (DEVICE_POLICY_SERVICE.equals(name)) {
            return sDevicePolicyManager;
        }
        return null;
    }

    public String getSystemServiceName(Class<?> serviceClass) {
        if (serviceClass == android.view.WindowManager.class) {
            return WINDOW_SERVICE;
        }
        if (serviceClass == android.media.AudioManager.class) {
            return AUDIO_SERVICE;
        }
        if (serviceClass == android.view.accessibility.AccessibilityManager.class) {
            return ACCESSIBILITY_SERVICE;
        }
        if (serviceClass == android.view.inputmethod.InputMethodManager.class) {
            return INPUT_METHOD_SERVICE;
        }
        if (serviceClass == android.location.LocationManager.class) {
            return LOCATION_SERVICE;
        }
        if (serviceClass == android.view.autofill.AutofillManager.class) {
            return AUTOFILL_SERVICE;
        }
        if (serviceClass == android.os.PowerManager.class) {
            return POWER_SERVICE;
        }
        if (serviceClass == android.app.ActivityManager.class) {
            return ACTIVITY_SERVICE;
        }
        if (serviceClass == android.app.AlarmManager.class) {
            return ALARM_SERVICE;
        }
        if (serviceClass == android.app.KeyguardManager.class) {
            return KEYGUARD_SERVICE;
        }
        if (serviceClass == android.app.NotificationManager.class) {
            return NOTIFICATION_SERVICE;
        }
        if (serviceClass == android.os.UserManager.class) {
            return USER_SERVICE;
        }
        if (serviceClass == android.app.StatusBarManager.class) {
            return STATUS_BAR_SERVICE;
        }
        if (serviceClass == android.view.contentcapture.ContentCaptureManager.class) {
            return CONTENT_CAPTURE_MANAGER_SERVICE;
        }
        if (serviceClass == android.content.pm.CrossProfileApps.class) {
            return CROSS_PROFILE_APPS_SERVICE;
        }
        if (serviceClass == android.app.GameManager.class) {
            return GAME_SERVICE;
        }
        if (serviceClass == android.app.admin.DevicePolicyManager.class) {
            return DEVICE_POLICY_SERVICE;
        }
        return null;
    }

    private static final android.os.PowerManager sPowerManager = new android.os.PowerManager();
    private static final android.app.ActivityManager sActivityManager = new android.app.ActivityManager();
    private static final android.app.AlarmManager sAlarmManager = new android.app.AlarmManager();
    private static final android.app.KeyguardManager sKeyguardManager = new android.app.KeyguardManager();
    private static final android.app.NotificationManager sNotificationManager = new android.app.NotificationManager();
    private static final android.os.UserManager sUserManager = new android.os.UserManager();
    private static final android.app.admin.DevicePolicyManager sDevicePolicyManager =
            new android.app.admin.DevicePolicyManager();

    public CharSequence getText(int resId) {
        // 资源文本是宿主提供的能力，经 VmContext 解析；失败回落 guest Resources。
        CharSequence text = VmContext.resolveString(this, resId);
        return text != null ? text : getResources().getText(resId);
    }

    public Resources.Theme getTheme() {
        return VmContext.getTheme(this);
    }

    public Drawable getWallpaper() {
        return VmContext.getWallpaper(this);
    }

    public int getWallpaperDesiredMinimumHeight() {
        return VmContext.getWallpaperDesiredMinimumHeight(this);
    }

    public int getWallpaperDesiredMinimumWidth() {
        return VmContext.getWallpaperDesiredMinimumWidth(this);
    }

    public void grantUriPermission(String toPackage, Uri uri, int modeFlags) {
        VmContext.grantUriPermission(this, toPackage, uri, modeFlags);
    }

    public boolean isDeviceProtectedStorage() {
        return VmContext.isDeviceProtectedStorage(this);
    }

    public boolean isRestricted() {
        return VmContext.isRestricted(this);
    }

    public boolean isUiContext() {
        return VmContext.isUiContext(this);
    }

    public boolean moveDatabaseFrom(Context sourceContext, String name) {
        return VmContext.moveDatabaseFrom(this, sourceContext, name);
    }

    public boolean moveSharedPreferencesFrom(Context sourceContext, String name) {
        return VmContext.moveSharedPreferencesFrom(this, sourceContext, name);
    }

    public FileInputStream openFileInput(String name) throws FileNotFoundException {
        return VmContext.openFileInput(this, name);
    }

    public FileOutputStream openFileOutput(String name, int mode) throws FileNotFoundException {
        return VmContext.openFileOutput(this, name, mode);
    }

    public android.database.sqlite.SQLiteDatabase openOrCreateDatabase(String name, int mode, android.database.sqlite.SQLiteDatabase.CursorFactory factory) {
        return VmContext.openOrCreateDatabase(this, name, mode, factory);
    }

    public android.database.sqlite.SQLiteDatabase openOrCreateDatabase(String name, int mode, android.database.sqlite.SQLiteDatabase.CursorFactory factory, android.database.DatabaseErrorHandler errorHandler) {
        return VmContext.openOrCreateDatabase(this, name, mode, factory, errorHandler);
    }

    public Drawable peekWallpaper() {
        return VmContext.peekWallpaper(this);
    }

    public void registerComponentCallbacks(ComponentCallbacks callbacks) {
        VmContext.registerComponentCallbacks(this, callbacks);
    }

    public Intent registerReceiver(BroadcastReceiver receiver, IntentFilter filter) {
        return VmContext.registerReceiver(this, receiver, filter);
    }

    public Intent registerReceiver(BroadcastReceiver receiver, IntentFilter filter, int flags) {
        return VmContext.registerReceiver(this, receiver, filter, flags);
    }

    public Intent registerReceiver(BroadcastReceiver receiver, IntentFilter filter, String broadcastPermission, Handler scheduler) {
        return VmContext.registerReceiver(this, receiver, filter, broadcastPermission, scheduler);
    }

    public Intent registerReceiver(BroadcastReceiver receiver, IntentFilter filter, String broadcastPermission, Handler scheduler, int flags) {
        return VmContext.registerReceiver(this, receiver, filter, broadcastPermission, scheduler, flags);
    }

    public void registerDeviceIdChangeListener(Executor executor, IntConsumer listener) {
        VmContext.registerDeviceIdChangeListener(this, executor, listener);
    }

    public void rebindService(ServiceConnection connection, BindServiceFlags flags) {
        VmContext.rebindService(this, connection, flags);
    }

    public void removeStickyBroadcast(Intent intent) {
        VmContext.removeStickyBroadcast(this, intent);
    }

    public void removeStickyBroadcastAsUser(Intent intent, UserHandle user) {
        VmContext.removeStickyBroadcastAsUser(this, intent, user);
    }

    public void revokeUriPermission(Uri uri, int modeFlags) {
        VmContext.revokeUriPermission(this, uri, modeFlags);
    }

    public void revokeUriPermission(String targetPackage, Uri uri, int modeFlags) {
        VmContext.revokeUriPermission(this, targetPackage, uri, modeFlags);
    }

    public void revokeSelfPermissionOnKill(String permission) {
        VmContext.revokeSelfPermissionOnKill(this, permission);
    }

    public void revokeSelfPermissionsOnKill(Collection<String> permissions) {
        VmContext.revokeSelfPermissionsOnKill(this, permissions);
    }

    public void sendBroadcast(Intent intent) {
        VmContext.sendBroadcast(this, intent);
    }

    public void sendBroadcast(Intent intent, String receiverPermission) {
        VmContext.sendBroadcast(this, intent, receiverPermission);
    }

    public void sendBroadcast(Intent intent, String receiverPermission, Bundle options) {
        VmContext.sendBroadcast(this, intent, receiverPermission, options);
    }

    public void sendBroadcastAsUser(Intent intent, UserHandle user) {
        VmContext.sendBroadcastAsUser(this, intent, user);
    }

    public void sendBroadcastAsUser(Intent intent, UserHandle user, String receiverPermission) {
        VmContext.sendBroadcastAsUser(this, intent, user, receiverPermission);
    }

    public void sendBroadcastWithMultiplePermissions(
            Intent intent,
            String[] receiverPermissions) {
        sendBroadcast(intent);
    }

    public void sendOrderedBroadcast(Intent intent, String receiverPermission) {
        VmContext.sendOrderedBroadcast(this, intent, receiverPermission);
    }

    public void sendOrderedBroadcast(Intent intent, String receiverPermission, Bundle options) {
        VmContext.sendOrderedBroadcast(this, intent, receiverPermission, options);
    }

    public void sendOrderedBroadcast(Intent intent, String receiverPermission, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendOrderedBroadcast(this, intent, receiverPermission, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void sendOrderedBroadcast(Intent intent, String receiverPermission, Bundle options, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendOrderedBroadcast(this, intent, receiverPermission, options, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void sendOrderedBroadcast(Intent intent, String receiverPermission, String receiverAppOp, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendOrderedBroadcast(this, intent, receiverPermission, receiverAppOp, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void sendOrderedBroadcastAsUser(Intent intent, UserHandle user, String receiverPermission, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendOrderedBroadcastAsUser(this, intent, user, receiverPermission, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void sendStickyBroadcast(Intent intent) {
        VmContext.sendStickyBroadcast(this, intent);
    }

    public void sendStickyBroadcast(Intent intent, Bundle options) {
        VmContext.sendStickyBroadcast(this, intent, options);
    }

    public void sendStickyBroadcastAsUser(Intent intent, UserHandle user) {
        VmContext.sendStickyBroadcastAsUser(this, intent, user);
    }

    public void sendStickyOrderedBroadcast(Intent intent, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendStickyOrderedBroadcast(this, intent, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void sendStickyOrderedBroadcastAsUser(Intent intent, UserHandle user, BroadcastReceiver resultReceiver, Handler scheduler, int initialCode, String initialData, Bundle initialExtras) {
        VmContext.sendStickyOrderedBroadcastAsUser(this, intent, user, resultReceiver, scheduler, initialCode, initialData, initialExtras);
    }

    public void setTheme(int resId) {
        VmContext.setTheme(this, resId);
    }

    public void setWallpaper(Bitmap bitmap) throws IOException {
        VmContext.setWallpaper(this, bitmap);
    }

    public void setWallpaper(InputStream data) throws IOException {
        VmContext.setWallpaper(this, data);
    }

    public void startActivities(Intent[] intents) {
        VmContext.startActivities(this, intents);
    }

    public void startActivities(Intent[] intents, Bundle options) {
        VmContext.startActivities(this, intents, options);
    }

    public void startActivity(Intent intent) {
        VmContext.startActivity(this, intent);
    }

    public void startActivity(Intent intent, Bundle options) {
        VmContext.startActivity(this, intent, options);
    }

    public boolean startInstrumentation(ComponentName className, String profileFile, Bundle arguments) {
        return VmContext.startInstrumentation(this, className, profileFile, arguments);
    }

    public ComponentName startForegroundService(Intent service) {
        return VmContext.startForegroundService(this, service);
    }

    public void startIntentSender(android.content.IntentSender intent, Intent fillInIntent, int flagsMask, int flagsValues, int extraFlags) throws android.content.IntentSender.SendIntentException {
        VmContext.startIntentSender(this, intent, fillInIntent, flagsMask, flagsValues, extraFlags);
    }

    public void startIntentSender(android.content.IntentSender intent, Intent fillInIntent, int flagsMask, int flagsValues, int extraFlags, Bundle options) throws android.content.IntentSender.SendIntentException {
        VmContext.startIntentSender(this, intent, fillInIntent, flagsMask, flagsValues, extraFlags, options);
    }

    public ComponentName startService(Intent service) {
        return service == null ? null : service.getComponent();
    }

    public boolean stopService(Intent service) {
        return VmContext.stopService(this, service);
    }

    public void unbindService(ServiceConnection connection) {
        VmContext.unbindService(this, connection);
    }

    public void unregisterComponentCallbacks(ComponentCallbacks callbacks) {
        VmContext.unregisterComponentCallbacks(this, callbacks);
    }

    public void unregisterDeviceIdChangeListener(IntConsumer listener) {
        VmContext.unregisterDeviceIdChangeListener(this, listener);
    }

    public void unregisterReceiver(BroadcastReceiver receiver) {
        VmContext.unregisterReceiver(this, receiver);
    }

    public void updateServiceBindings(Collection<UpdateBindingParams> params) {
        VmContext.updateServiceBindings(this, params);
    }

    public void updateServiceGroup(ServiceConnection connection, int group, int importance) {
        VmContext.updateServiceGroup(this, connection, group, importance);
    }

    public int getColor(int resId) {
        return VmContext.getColor(this, resId);
    }

    public android.content.res.ColorStateList getColorStateList(int resId) {
        return VmContext.getColorStateList(this, resId);
    }

    public Drawable getDrawable(int resId) {
        return VmContext.getDrawable(this, resId);
    }

    private static final String ANDROID_NS =
            "http://schemas.android.com/apk/res/android";

    public android.content.res.TypedArray obtainStyledAttributes(
            int[] attrs) {
        return buildStyledAttributes(null, attrs);
    }

    public android.content.res.TypedArray obtainStyledAttributes(
            int resId,
            int[] attrs) {
        return buildStyledAttributes(null, attrs);
    }

    public android.content.res.TypedArray obtainStyledAttributes(
            android.util.AttributeSet set,
            int[] attrs) {
        return buildStyledAttributes(set, attrs);
    }

    public android.content.res.TypedArray obtainStyledAttributes(
            android.util.AttributeSet set,
            int[] attrs,
            int defStyleAttr,
            int defStyleRes) {
        return buildStyledAttributes(set, attrs);
    }

    /**
     * 从 guest AttributeSet 装配 TypedArray。数据布局与资源缝一致：
     * 每属性 6 槽 [type, data, ...]；layout_width/height 固定在前两位
     * （ViewGroup_Layout 与 ViewGroup_MarginLayout 都如此），其余属性后续补。
     *
     * <p>{@code mRsrcs[i]} 严格按 AOSP 口径：只有该属性确实取到值时才写入
     * styleable 下标，否则留 0（{@code getIndexCount()} 统计的正是这些非零
     * 下标，{@code hasValue()} 同源）。旧实现把整段 styleable 都标成「有值」，
     * 于是 {@code obtainStyledAttributes(null, styleable)} 也报出满表下标——
     * 像 ConstraintLayout.LayoutParams 那种「读到某属性即改写另一字段」的
     * 构造函数会在属性缺省时误触发：命中 layout_constraintHeight_percent
     * 一项就把 matchConstraintDefaultHeight 改成 PERCENT、percent 停在默认
     * 1.0，match_constraint 子项被撑成整父高，后面的兄弟被挤出窗口。
     */
    private android.content.res.TypedArray buildStyledAttributes(
            android.util.AttributeSet set,
            int[] attrs) {
        int count = attrs == null ? 0 : attrs.length;
        int[] rsrcs = new int[count];
        int[] data = new int[count * 6];
        String[] strings = new String[count];
        int stringCount = 0;
        if (set instanceof android.util.VmAttributeSet) {
            // AOSP obtainStyledAttributes 口径：按请求的 attr id 做 styleable 匹配，
            // 命中后把类型/值写入 TypedArray（同名属性由 VmAttributeSet 保存的
            // 资源 id 定位，名称被混淆也不影响）。缺省项保持 rsrcs=0/TYPE_NULL。
            android.util.VmAttributeSet vm = (android.util.VmAttributeSet) set;
            for (int i = 0; i < count; i++) {
                int aid = attrs[i];
                if (aid == 0) continue;
                for (int j = 0; j < vm.resIds.length; j++) {
                    if (vm.resIds[j] != aid) continue;
                    int type = j < vm.types.length ? vm.types[j]
                            : android.util.TypedValue.TYPE_NULL;
                    int value = j < vm.datas.length ? vm.datas[j] : 0;
                    rsrcs[i] = aid;
                    int base = i * 6;
                    data[base] = type;
                    if (type == android.util.TypedValue.TYPE_STRING) {
                        strings[stringCount] = j < vm.values.length ? vm.values[j] : null;
                        data[base + 1] = stringCount;
                        stringCount++;
                    } else {
                        data[base + 1] = value;
                        if (type == android.util.TypedValue.TYPE_REFERENCE
                                || type == 0x07) {
                            data[base + 3] = value;
                        }
                    }
                    break;
                }
            }
        } else if (set != null) {
            putStyledInt(data, rsrcs, attrs, 0, set, "layout_width");
            putStyledInt(data, rsrcs, attrs, 1, set, "layout_height");
        }
        if (stringCount == 0) {
            return new android.content.res.TypedArray(null, rsrcs, data, count);
        }
        String[] usedStrings = new String[stringCount];
        System.arraycopy(strings, 0, usedStrings, 0, stringCount);
        return new android.content.res.TypedArray(null, rsrcs, data, count, usedStrings);
    }

    /** 属性缺省时什么都不写：rsrcs 留 0、data 留 TYPE_NULL（getXxx 回落 defValue）。 */
    private static void putStyledInt(int[] data, int[] rsrcs, int[] attrs, int index,
                                     android.util.AttributeSet set,
                                     String name) {
        if (index < 0 || index >= rsrcs.length) return;
        int sentinel = Integer.MIN_VALUE;
        int value = set.getAttributeIntValue(ANDROID_NS, name, sentinel);
        if (value == sentinel) value = set.getAttributeIntValue(null, name, sentinel);
        if (value == sentinel) return;
        int base = index * 6;
        data[base] = android.util.TypedValue.TYPE_INT_DEC;
        data[base + 1] = value;
        rsrcs[index] = attrs[index];
    }

    private android.content.res.TypedArray emptyStyledAttributes() {
        return new android.content.res.TypedArray(
                null, new int[0], new int[0], 0);
    }

    private static File ensureDir(File dir) {
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    public final <T> T getSystemService(Class<T> serviceClass) {
        if (serviceClass == null) {
            throw new NullPointerException("serviceClass == null");
        }
        String name = getSystemServiceName(serviceClass);
        @SuppressWarnings("unchecked")
        T service = (T) getSystemService(name);
        return service;
    }
}
