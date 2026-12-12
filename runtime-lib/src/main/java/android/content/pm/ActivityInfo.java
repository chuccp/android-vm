package android.content.pm;

/**
 * AOSP android.content.pm.ActivityInfo（lib 纯 Java 数据类，零 native）。
 *
 * <p>清单 <activity> 的元数据投影：类链 PackageItemInfo <- ComponentInfo <-
 * ActivityInfo。字段与常量面按 AOSP 公开 API；值装配仍由 VM 侧投影。
 */
public class ActivityInfo extends ComponentInfo {
    public static final int LAUNCH_MULTIPLE = 0;
    public static final int LAUNCH_SINGLE_TOP = 1;
    public static final int LAUNCH_SINGLE_TASK = 2;
    public static final int LAUNCH_SINGLE_INSTANCE = 3;

    public static final int SCREEN_ORIENTATION_UNSET = -2;
    public static final int SCREEN_ORIENTATION_UNSPECIFIED = -1;
    public static final int SCREEN_ORIENTATION_LANDSCAPE = 0;
    public static final int SCREEN_ORIENTATION_PORTRAIT = 1;
    public static final int SCREEN_ORIENTATION_USER = 2;
    public static final int SCREEN_ORIENTATION_BEHIND = 3;
    public static final int SCREEN_ORIENTATION_SENSOR = 4;
    public static final int SCREEN_ORIENTATION_NOSENSOR = 5;
    public static final int SCREEN_ORIENTATION_SENSOR_LANDSCAPE = 6;
    public static final int SCREEN_ORIENTATION_SENSOR_PORTRAIT = 7;
    public static final int SCREEN_ORIENTATION_REVERSE_LANDSCAPE = 8;
    public static final int SCREEN_ORIENTATION_REVERSE_PORTRAIT = 9;
    public static final int SCREEN_ORIENTATION_FULL_SENSOR = 10;
    public static final int SCREEN_ORIENTATION_USER_LANDSCAPE = 11;
    public static final int SCREEN_ORIENTATION_USER_PORTRAIT = 12;
    public static final int SCREEN_ORIENTATION_FULL_USER = 13;
    public static final int SCREEN_ORIENTATION_LOCKED = 14;

    public int theme;
    public int launchMode = LAUNCH_MULTIPLE;
    public int configChanges;
    public String parentActivityName;
    public int screenOrientation = SCREEN_ORIENTATION_UNSPECIFIED;
    public String permission;
    public String taskAffinity;
    public String targetActivity;
    public int flags;
    public int softInputMode;
    public int uiOptions;

    public ActivityInfo() {
    }

    public int getThemeResource() {
        return theme;
    }
}
