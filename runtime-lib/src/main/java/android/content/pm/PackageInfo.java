package android.content.pm;

import android.os.Parcelable;
import android.os.Parcel;

public class PackageInfo implements Parcelable {
    public String packageName;
    public String versionName;
    public long versionCode;
    public ApplicationInfo applicationInfo;
    public Signature[] signatures;
    public SigningInfo signingInfo;
    public String[] requestedPermissions;
    public long firstInstallTime;
    public long lastUpdateTime;
    public android.content.pm.ActivityInfo[] activities;
    public android.content.pm.ServiceInfo[] services;
    public android.content.pm.ProviderInfo[] providers;
    public android.content.pm.ActivityInfo[] receivers;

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
