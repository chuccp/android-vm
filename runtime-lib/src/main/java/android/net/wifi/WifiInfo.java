package android.net.wifi;

/**
 * Guest 侧 android.net.wifi.WifiInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiInfo implements android.net.TransportInfo {

    public static final java.lang.String FREQUENCY_UNITS = "MHz";
    public static final java.lang.String LINK_SPEED_UNITS = "Mbps";
    public static final int LINK_SPEED_UNKNOWN = -1;
    public static final int SECURITY_TYPE_DPP = 13;
    public static final int SECURITY_TYPE_EAP = 3;
    public static final int SECURITY_TYPE_EAP_WPA3_ENTERPRISE = 9;
    public static final int SECURITY_TYPE_EAP_WPA3_ENTERPRISE_192_BIT = 5;
    public static final int SECURITY_TYPE_OPEN = 0;
    public static final int SECURITY_TYPE_OSEN = 10;
    public static final int SECURITY_TYPE_OWE = 6;
    public static final int SECURITY_TYPE_PASSPOINT_R1_R2 = 11;
    public static final int SECURITY_TYPE_PASSPOINT_R3 = 12;
    public static final int SECURITY_TYPE_PSK = 2;
    public static final int SECURITY_TYPE_SAE = 4;
    public static final int SECURITY_TYPE_UNKNOWN = -1;
    public static final int SECURITY_TYPE_WAPI_CERT = 8;
    public static final int SECURITY_TYPE_WAPI_PSK = 7;
    public static final int SECURITY_TYPE_WEP = 1;

    public WifiInfo() {
    }

    public java.lang.String getSSID() {
        return android.content.VmContext.networkSsid();
    }

    public java.lang.String getBSSID() {
        return android.content.VmContext.networkBssid();
    }

    public android.net.MacAddress getApMldMacAddress() {
        return null;
    }

    public int getApMloLinkId() {
        return 0;
    }

    public java.util.List getAffiliatedMloLinks() {
        return null;
    }

    public java.util.List getAssociatedMloLinks() {
        return null;
    }

    public int getRssi() {
        return 0;
    }

    public int getWifiStandard() {
        return 0;
    }

    public int getLinkSpeed() {
        return 0;
    }

    public int getTxLinkSpeedMbps() {
        return 0;
    }

    public int getMaxSupportedTxLinkSpeedMbps() {
        return 0;
    }

    public int getRxLinkSpeedMbps() {
        return 0;
    }

    public int getMaxSupportedRxLinkSpeedMbps() {
        return 0;
    }

    public int getFrequency() {
        return 0;
    }

    public java.lang.String getMacAddress() {
        return android.content.VmContext.networkMacAddress();
    }

    public boolean isRestricted() {
        return false;
    }

    public java.lang.String getPasspointFqdn() {
        return null;
    }

    public java.lang.String getPasspointProviderFriendlyName() {
        return null;
    }

    public int getSubscriptionId() {
        return 0;
    }

    public int getNetworkId() {
        return 0;
    }

    public android.net.wifi.SupplicantState getSupplicantState() {
        return null;
    }

    public int getIpAddress() {
        return 0;
    }

    public boolean getHiddenSSID() {
        return false;
    }

    public static android.net.NetworkInfo.DetailedState getDetailedStateOf(android.net.wifi.SupplicantState a0) {
        return null;
    }

    public java.lang.String toString() {
        return "WifiInfo{SSID=" + getSSID() + ", BSSID=" + getBSSID()
                + ", MAC=" + getMacAddress() + "}";
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String getPasspointUniqueId() {
        return null;
    }

    public java.util.List getInformationElements() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public android.net.wifi.WifiInfo makeCopy(long a0) {
        return null;
    }

    public long getApplicableRedactions() {
        return 0L;
    }

    public int getCurrentSecurityType() {
        return 0;
    }

    public final class Builder {

        public Builder() {
        }

        public android.net.wifi.WifiInfo.Builder setSsid(byte[] a0) {
            return null;
        }

        public android.net.wifi.WifiInfo.Builder setBssid(java.lang.String a0) {
            return null;
        }

        public android.net.wifi.WifiInfo.Builder setRssi(int a0) {
            return null;
        }

        public android.net.wifi.WifiInfo.Builder setNetworkId(int a0) {
            return null;
        }

        public android.net.wifi.WifiInfo.Builder setSubscriptionId(int a0) {
            return null;
        }

        public android.net.wifi.WifiInfo.Builder setCurrentSecurityType(int a0) {
            return null;
        }

        public android.net.wifi.WifiInfo build() {
            return null;
        }
    }
}
