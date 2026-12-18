package android.os;

/**
 * Guest 侧 android.os.Environment（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Environment {

    public static final java.lang.String DIRECTORY_ALARMS = null;
    public static final java.lang.String DIRECTORY_AUDIOBOOKS = null;
    public static final java.lang.String DIRECTORY_DCIM = null;
    public static final java.lang.String DIRECTORY_DOCUMENTS = null;
    public static final java.lang.String DIRECTORY_DOWNLOADS = null;
    public static final java.lang.String DIRECTORY_MOVIES = null;
    public static final java.lang.String DIRECTORY_MUSIC = null;
    public static final java.lang.String DIRECTORY_NOTIFICATIONS = null;
    public static final java.lang.String DIRECTORY_PICTURES = null;
    public static final java.lang.String DIRECTORY_PODCASTS = null;
    public static final java.lang.String DIRECTORY_RECORDINGS = null;
    public static final java.lang.String DIRECTORY_RINGTONES = null;
    public static final java.lang.String DIRECTORY_SCREENSHOTS = null;
    public static final java.lang.String MEDIA_BAD_REMOVAL = "bad_removal";
    public static final java.lang.String MEDIA_CHECKING = "checking";
    public static final java.lang.String MEDIA_EJECTING = "ejecting";
    public static final java.lang.String MEDIA_MOUNTED = "mounted";
    public static final java.lang.String MEDIA_MOUNTED_READ_ONLY = "mounted_ro";
    public static final java.lang.String MEDIA_NOFS = "nofs";
    public static final java.lang.String MEDIA_REMOVED = "removed";
    public static final java.lang.String MEDIA_SHARED = "shared";
    public static final java.lang.String MEDIA_UNKNOWN = "unknown";
    public static final java.lang.String MEDIA_UNMOUNTABLE = "unmountable";
    public static final java.lang.String MEDIA_UNMOUNTED = "unmounted";

    public Environment() {
    }

    public static java.io.File getRootDirectory() {
        return null;
    }

    public static java.io.File getStorageDirectory() {
        return null;
    }

    public static java.io.File getDataDirectory() {
        return null;
    }

    public static java.io.File getExternalStorageDirectory() {
        return null;
    }

    public static java.io.File getExternalStoragePublicDirectory(java.lang.String a0) {
        return null;
    }

    public static java.io.File getDownloadCacheDirectory() {
        return null;
    }

    public static java.lang.String getExternalStorageState() {
        return null;
    }

    public static java.lang.String getStorageState(java.io.File a0) {
        return null;
    }

    public static java.lang.String getExternalStorageState(java.io.File a0) {
        return null;
    }

    public static boolean isExternalStorageRemovable() {
        return false;
    }

    public static boolean isExternalStorageRemovable(java.io.File a0) {
        return false;
    }

    public static boolean isExternalStorageEmulated() {
        return false;
    }

    public static boolean isExternalStorageEmulated(java.io.File a0) {
        return false;
    }

    public static boolean isExternalStorageLegacy() {
        return false;
    }

    public static boolean isExternalStorageLegacy(java.io.File a0) {
        return false;
    }

    public static boolean isExternalStorageManager() {
        return false;
    }

    public static boolean isExternalStorageManager(java.io.File a0) {
        return false;
    }
}
