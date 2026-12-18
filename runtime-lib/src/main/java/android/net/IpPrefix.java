package android.net;

/**
 * Guest 侧 android.net.IpPrefix（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class IpPrefix implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public IpPrefix() {
    }

    public IpPrefix(java.net.InetAddress a0, int a1) {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.net.InetAddress getAddress() {
        return null;
    }

    public byte[] getRawAddress() {
        return null;
    }

    public int getPrefixLength() {
        return 0;
    }

    public boolean contains(java.net.InetAddress a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
