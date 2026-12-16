package android.content.pm;

import android.os.Parcelable;
import android.os.Parcel;

public class ApplicationInfo implements Parcelable {
    public String packageName;
    public String sourceDir;
    public String publicSourceDir;
    public String dataDir;
    public int uid;
    public String nativeLibraryDir;
    public String deviceProtectedDataDir;
    public int targetSdkVersion;
    public int minSdkVersion;
    public int flags;

    public ApplicationInfo() {
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }
}
