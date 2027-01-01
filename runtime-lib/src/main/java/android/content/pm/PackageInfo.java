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
    public String[] splitNames;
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
        dest.writeString(packageName);
        dest.writeString(versionName);
        dest.writeLong(versionCode);
        dest.writeParcelable(applicationInfo, flags);
        writeSignatures(dest, signatures);
        if (signingInfo == null) {
            dest.writeInt(-1);
        } else {
            dest.writeInt(1);
            writeSignatures(dest, signingInfo.getApkContentsSigners());
        }
        dest.writeStringArray(requestedPermissions);
        dest.writeLong(firstInstallTime);
        dest.writeLong(lastUpdateTime);
        // ActivityInfo/ServiceInfo/ProviderInfo 尚未实现 Parcelable，
        // 对应数组无法真实序列化，按 AOSP 习惯写 null 占位。
        dest.writeInt(-1); // activities
        dest.writeInt(-1); // services
        dest.writeInt(-1); // providers
        dest.writeInt(-1); // receivers
    }

    private static void writeSignatures(Parcel dest, Signature[] signatures) {
        if (signatures == null) {
            dest.writeInt(-1);
            return;
        }
        dest.writeInt(signatures.length);
        for (Signature signature : signatures) {
            dest.writeByteArray(signature == null ? null : signature.toByteArray());
        }
    }

    private static Signature[] readSignatures(Parcel source) {
        int count = source.readInt();
        if (count < 0) return null;
        Signature[] signatures = new Signature[count];
        for (int i = 0; i < count; i++) {
            byte[] bytes = source.createByteArray();
            signatures[i] = bytes == null ? null : new Signature(bytes);
        }
        return signatures;
    }

    public static final Parcelable.Creator<PackageInfo> CREATOR =
            new Parcelable.Creator<PackageInfo>() {
                @Override
                public PackageInfo createFromParcel(Parcel source) {
                    PackageInfo info = new PackageInfo();
                    ClassLoader loader = PackageInfo.class.getClassLoader();
                    info.packageName = source.readString();
                    info.versionName = source.readString();
                    info.versionCode = source.readLong();
                    info.applicationInfo = source.readParcelable(loader);
                    info.signatures = readSignatures(source);
                    int signingFlag = source.readInt();
                    if (signingFlag >= 0) {
                        Signature[] signers = readSignatures(source);
                        info.signingInfo = new SigningInfo(
                                signers == null ? new Signature[0] : signers);
                    }
                    info.requestedPermissions = source.createStringArray();
                    info.firstInstallTime = source.readLong();
                    info.lastUpdateTime = source.readLong();
                    source.readInt(); // activities 占位
                    source.readInt(); // services 占位
                    source.readInt(); // providers 占位
                    source.readInt(); // receivers 占位
                    return info;
                }

                @Override
                public PackageInfo[] newArray(int size) {
                    return new PackageInfo[size];
                }
            };
}
