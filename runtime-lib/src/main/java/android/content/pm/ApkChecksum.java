package android.content.pm;

/**
 * Guest 侧 android.content.pm.ApkChecksum（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ApkChecksum implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public ApkChecksum() {
    }

    public int getType() {
        return 0;
    }

    public byte[] getValue() {
        return null;
    }

    public java.security.cert.Certificate getInstallerCertificate() {
        return null;
    }

    public java.lang.String getSplitName() {
        return null;
    }

    public java.lang.String getInstallerPackageName() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }
}
