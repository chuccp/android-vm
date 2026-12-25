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
    public String[] splitSourceDirs;
    public String[] splitPublicSourceDirs;

    public CharSequence nonLocalizedLabel;

    public Bundle metaData;

    public int uid;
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

    public ApplicationInfo() {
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