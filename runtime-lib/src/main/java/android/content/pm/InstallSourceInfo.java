package android.content.pm;

import android.os.Parcel;
import android.os.Parcelable;

/** Install source metadata (AOSP public API projection). */
public final class InstallSourceInfo implements Parcelable {
    public static final int PACKAGE_SOURCE_OTHER = 0;
    public static final int PACKAGE_SOURCE_STORE = 1;
    public static final int PACKAGE_SOURCE_LOCAL_FILE = 2;
    public static final int PACKAGE_SOURCE_DOWNLOADED_FILE = 3;
    public static final int PACKAGE_SOURCE_UNSPECIFIED = -1;

    private final String mInitiatingPackageName;
    private final String mOriginatingPackageName;
    private final String mInstallingPackageName;
    private final String mUpdateOwnerPackageName;
    private final int mPackageSource;

    public InstallSourceInfo(String initiatingPackageName, SigningInfo initiatingPackageSigningInfo,
            String originatingPackageName, String packageName, SigningInfo packageSigningInfo) {
        this(initiatingPackageName, originatingPackageName, packageName, null, PACKAGE_SOURCE_OTHER);
    }

    public InstallSourceInfo(String initiatingPackageName, String originatingPackageName,
            String installingPackageName, String updateOwnerPackageName, int packageSource) {
        mInitiatingPackageName = initiatingPackageName;
        mOriginatingPackageName = originatingPackageName;
        mInstallingPackageName = installingPackageName;
        mUpdateOwnerPackageName = updateOwnerPackageName;
        mPackageSource = packageSource;
    }

    public String getInitiatingPackageName() {
        return mInitiatingPackageName;
    }

    public SigningInfo getInitiatingPackageSigningInfo() {
        return null;
    }

    public String getOriginatingPackageName() {
        return mOriginatingPackageName;
    }

    public String getInstallingPackageName() {
        return mInstallingPackageName;
    }

    public String getUpdateOwnerPackageName() {
        return mUpdateOwnerPackageName;
    }

    public int getPackageSource() {
        return mPackageSource;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(mInitiatingPackageName);
        dest.writeString(mOriginatingPackageName);
        dest.writeString(mInstallingPackageName);
        dest.writeString(mUpdateOwnerPackageName);
        dest.writeInt(mPackageSource);
    }

    public static final Parcelable.Creator<InstallSourceInfo> CREATOR =
            new Parcelable.Creator<InstallSourceInfo>() {
                @Override
                public InstallSourceInfo createFromParcel(Parcel source) {
                    return new InstallSourceInfo(source.readString(), source.readString(),
                            source.readString(), source.readString(), source.readInt());
                }

                @Override
                public InstallSourceInfo[] newArray(int size) {
                    return new InstallSourceInfo[size];
                }
            };
}
