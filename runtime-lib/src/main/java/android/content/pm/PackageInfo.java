package android.content.pm;

import android.os.Parcelable;
import android.os.Parcel;

public class PackageInfo implements Parcelable {
    public String packageName;
    public String versionName;
    public long versionCode;
    public ApplicationInfo applicationInfo;

    public PackageInfo() {
    }

    public long getLongVersionCode() {
        return versionCode;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
    }
}
