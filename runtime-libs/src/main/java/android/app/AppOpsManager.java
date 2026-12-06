package android.app;

/**
 * VM AppOps projection. The host grants the container's normal application
 * capabilities; operations that are not modeled report MODE_DEFAULT.
 */
public class AppOpsManager {
    public static final int MODE_ALLOWED = 0;
    public static final int MODE_IGNORED = 1;
    public static final int MODE_ERRORED = 2;
    public static final int MODE_DEFAULT = 3;

    public static final String OPSTR_CAMERA = "android:camera";
    public static final String OPSTR_GET_USAGE_STATS = "android:get_usage_stats";
    public static final String OPSTR_COARSE_LOCATION = "android:coarse_location";
    public static final String OPSTR_FINE_LOCATION = "android:fine_location";

    public int checkOp(String operation, int uid, String packageName) {
        return MODE_DEFAULT;
    }

    public int checkOpNoThrow(String operation, int uid, String packageName) {
        return MODE_DEFAULT;
    }

    public int unsafeCheckOpNoThrow(String operation, int uid, String packageName) {
        return MODE_DEFAULT;
    }

    public void checkPackage(int uid, String packageName) {
    }
}
