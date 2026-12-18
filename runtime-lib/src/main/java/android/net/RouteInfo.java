package android.net;

/**
 * Guest 侧 android.net.RouteInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RouteInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int RTN_THROW = 9;
    public static final int RTN_UNICAST = 1;
    public static final int RTN_UNREACHABLE = 7;

    public RouteInfo() {
    }

    public android.net.IpPrefix getDestination() {
        return null;
    }

    public java.net.InetAddress getGateway() {
        return null;
    }

    public java.lang.String getInterface() {
        return null;
    }

    public int getType() {
        return 0;
    }

    public boolean isDefaultRoute() {
        return false;
    }

    public boolean hasGateway() {
        return false;
    }

    public boolean matches(java.net.InetAddress a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
