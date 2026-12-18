package android.net;

/**
 * Guest 侧 android.net.DhcpInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DhcpInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public int dns1 = 0;
    public int dns2 = 0;
    public int gateway = 0;
    public int ipAddress = 0;
    public int leaseDuration = 0;
    public int netmask = 0;
    public int serverAddress = 0;

    public DhcpInfo() {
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
