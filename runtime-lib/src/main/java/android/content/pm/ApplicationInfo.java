package android.content.pm;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

/**
 * Guest-side projection of {@code android.content.pm.ApplicationInfo}.
 *
 * <p>The public SDK stub omits the framework's {@code @hide} members, but real
 * apps (Tinker, SoLoader, ...) still read them through reflection. Keep the
 * public field layout that apps commonly touch so reflection and direct field
 * access see the same names as on a real device.
 */
public class ApplicationInfo implements Parcelable {
    public String packageName;
    public String sourceDir;
    public String publicSourceDir;
    public String dataDir;
    public String nativeLibraryDir;
    public String primaryCpuAbi;
    public String secondaryCpuAbi;
    public String nativeLibraryRootDir;
    public String resourceDir;
    public String processName;
    public String taskAffinity;
    public String permission;
    public String deviceProtectedDataDir;
    public String backupAgentName;
    public String manageSpaceActivityName;
    public String className;
    public String appComponentFactory;
    public String[] splitSourceDirs;
    public String[] splitPublicSourceDirs;

    public CharSequence nonLocalizedLabel;

    public Bundle metaData;

    public int uid;
    public int labelRes;
    public int targetSdkVersion;
    public int minSdkVersion;
    public int flags;
    public int privateFlags;
    public int descriptionRes;
    public int theme;
    public int category;

    public boolean enabled = true;
    public boolean debuggable;
    public boolean extractNativeLibs = true;
    public boolean nativeLibraryRootRequiresIsa;
    public boolean allowsBackup;
    public boolean supportsRtl;
    public boolean hasCode = true;
    public boolean persistent;
    public boolean largeHeap;

    public static final int FLAG_SYSTEM = 1;
    public static final int FLAG_DEBUGGABLE = 2;
    public static final int FLAG_HAS_CODE = 4;
    public static final int FLAG_PERSISTENT = 8;
    public static final int FLAG_FACTORY_TEST = 16;
    public static final int FLAG_ALLOW_TASK_REPARENTING = 32;
    public static final int FLAG_ALLOW_CLEAR_USER_DATA = 64;
    public static final int FLAG_UPDATED_SYSTEM_APP = 128;
    public static final int FLAG_TEST_ONLY = 256;
    public static final int FLAG_SUPPORTS_SCREEN_DENSITIES = 1024;
    public static final int FLAG_VM_SAFE_MODE = 2048;
    public static final int FLAG_ALLOW_BACKUP = 32768;
    public static final int FLAG_KILL_AFTER_RESTORE = 65536;
    public static final int FLAG_RESTORE_ANY_VERSION = 131072;
    public static final int FLAG_EXTERNAL_STORAGE = 262144;
    public static final int FLAG_LARGE_HEAP = 1048576;
    public static final int FLAG_IS_DATA_ONLY = 1073741824;
    public static final int FLAG_SYSTEM_EXT = 536870912;
    public static final int FLAG_NOT_INSTALLED = 0;

    public ApplicationInfo() {
    }

    public CharSequence loadLabel(PackageManager pm) {
        if (nonLocalizedLabel != null) return nonLocalizedLabel;
        if (labelRes != 0 && pm != null) {
            CharSequence label = pm.getText(packageName, labelRes, this);
            if (label != null) return label;
        }
        return packageName;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }

    public static final Creator<ApplicationInfo> CREATOR =
            new Creator<ApplicationInfo>() {
                @Override
                public ApplicationInfo createFromParcel(Parcel source) {
                    return new ApplicationInfo();
                }

                @Override
                public ApplicationInfo[] newArray(int size) {
                    return new ApplicationInfo[size];
                }
            };
}