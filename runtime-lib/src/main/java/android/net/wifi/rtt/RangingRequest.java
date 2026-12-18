package android.net.wifi.rtt;

/**
 * Guest 侧 android.net.wifi.rtt.RangingRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RangingRequest implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public RangingRequest() {
    }

    public static int getMaxPeers() {
        return 0;
    }

    public static int getDefaultRttBurstSize() {
        return 0;
    }

    public static int getMinRttBurstSize() {
        return 0;
    }

    public static int getMaxRttBurstSize() {
        return 0;
    }

    public int getRttBurstSize() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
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

    public final class Builder {

        public Builder() {
        }

        public android.net.wifi.rtt.RangingRequest.Builder setRttBurstSize(int a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addAccessPoint(android.net.wifi.ScanResult a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addAccessPoints(java.util.List a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addResponder(android.net.wifi.rtt.ResponderConfig a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addResponders(java.util.List a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addNon80211mcCapableAccessPoint(android.net.wifi.ScanResult a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addNon80211mcCapableAccessPoints(java.util.List a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addWifiAwarePeer(android.net.MacAddress a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest.Builder addWifiAwarePeer(android.net.wifi.aware.PeerHandle a0) {
            return null;
        }

        public android.net.wifi.rtt.RangingRequest build() {
            return null;
        }
    }
}
