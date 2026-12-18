package android.net;

/**
 * Guest 侧 android.net.ProxyInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ProxyInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public ProxyInfo() {
    }

    public ProxyInfo(android.net.ProxyInfo a0) {
    }

    public static android.net.ProxyInfo buildDirectProxy(java.lang.String a0, int a1) {
        return null;
    }

    public static android.net.ProxyInfo buildDirectProxy(java.lang.String a0, int a1, java.util.List a2) {
        return null;
    }

    public static android.net.ProxyInfo buildPacProxy(android.net.Uri a0) {
        return null;
    }

    public static android.net.ProxyInfo buildPacProxy(android.net.Uri a0, int a1) {
        return null;
    }

    public android.net.Uri getPacFileUrl() {
        return null;
    }

    public java.lang.String getHost() {
        return null;
    }

    public int getPort() {
        return 0;
    }

    public java.lang.String[] getExclusionList() {
        return null;
    }

    public boolean isValid() {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int describeContents() {
        return 0;
    }

    public int hashCode() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
