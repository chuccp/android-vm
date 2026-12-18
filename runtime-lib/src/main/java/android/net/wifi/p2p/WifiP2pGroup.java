package android.net.wifi.p2p;

/**
 * Guest 侧 android.net.wifi.p2p.WifiP2pGroup（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiP2pGroup implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int NETWORK_ID_PERSISTENT = -2;
    public static final int NETWORK_ID_TEMPORARY = -1;

    public WifiP2pGroup() {
    }

    public WifiP2pGroup(android.net.wifi.p2p.WifiP2pGroup a0) {
    }

    public java.lang.String getNetworkName() {
        return null;
    }

    public boolean isGroupOwner() {
        return false;
    }

    public android.net.wifi.p2p.WifiP2pDevice getOwner() {
        return null;
    }

    public java.util.Collection getClientList() {
        return null;
    }

    public java.lang.String getPassphrase() {
        return null;
    }

    public java.lang.String getInterface() {
        return null;
    }

    public int getNetworkId() {
        return 0;
    }

    public int getFrequency() {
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
