package android.net.wifi.p2p;

/**
 * Guest 侧 android.net.wifi.p2p.WifiP2pDevice（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiP2pDevice implements android.os.Parcelable {

    public static final int AVAILABLE = 3;
    public static final int CONNECTED = 0;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int FAILED = 2;
    public static final int INVITED = 1;
    public static final int UNAVAILABLE = 4;
    public java.lang.String deviceAddress = null;
    public java.lang.String deviceName = null;
    public java.lang.String primaryDeviceType = null;
    public java.lang.String secondaryDeviceType = null;
    public int status = 0;

    public WifiP2pDevice() {
    }

    public WifiP2pDevice(android.net.wifi.p2p.WifiP2pDevice a0) {
    }

    public android.net.wifi.p2p.WifiP2pWfdInfo getWfdInfo() {
        return null;
    }

    public boolean wpsPbcSupported() {
        return false;
    }

    public boolean wpsKeypadSupported() {
        return false;
    }

    public boolean wpsDisplaySupported() {
        return false;
    }

    public boolean isServiceDiscoveryCapable() {
        return false;
    }

    public boolean isGroupOwner() {
        return false;
    }

    public void update(android.net.wifi.p2p.WifiP2pDevice a0) {
    }

    public java.util.List getVendorElements() {
        return null;
    }

    public java.net.InetAddress getIpAddress() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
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
