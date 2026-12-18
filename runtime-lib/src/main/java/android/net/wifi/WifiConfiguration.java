package android.net.wifi;

/**
 * Guest 侧 android.net.wifi.WifiConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiConfiguration implements android.os.Parcelable {

    public java.lang.String BSSID = null;
    public java.lang.String FQDN = null;
    public static final int RANDOMIZATION_AUTO = 3;
    public static final int RANDOMIZATION_NONE = 0;
    public static final int RANDOMIZATION_NON_PERSISTENT = 2;
    public static final int RANDOMIZATION_PERSISTENT = 1;
    public static final int SECURITY_TYPE_DPP = 13;
    public static final int SECURITY_TYPE_EAP = 3;
    public static final int SECURITY_TYPE_EAP_SUITE_B = 5;
    public static final int SECURITY_TYPE_EAP_WPA3_ENTERPRISE = 9;
    public static final int SECURITY_TYPE_EAP_WPA3_ENTERPRISE_192_BIT = 5;
    public static final int SECURITY_TYPE_OPEN = 0;
    public static final int SECURITY_TYPE_OWE = 6;
    public static final int SECURITY_TYPE_PSK = 2;
    public static final int SECURITY_TYPE_SAE = 4;
    public static final int SECURITY_TYPE_WAPI_CERT = 8;
    public static final int SECURITY_TYPE_WAPI_PSK = 7;
    public static final int SECURITY_TYPE_WEP = 1;
    public java.lang.String SSID = null;
    public java.util.BitSet allowedAuthAlgorithms = null;
    public java.util.BitSet allowedGroupCiphers = null;
    public java.util.BitSet allowedGroupManagementCiphers = null;
    public java.util.BitSet allowedKeyManagement = null;
    public java.util.BitSet allowedPairwiseCiphers = null;
    public java.util.BitSet allowedProtocols = null;
    public java.util.BitSet allowedSuiteBCiphers = null;
    public android.net.wifi.WifiEnterpriseConfig enterpriseConfig = null;
    public boolean hiddenSSID = false;
    public boolean isHomeProviderNetwork = false;
    public int networkId = 0;
    public java.lang.String preSharedKey = null;
    public int priority = 0;
    public java.lang.String providerFriendlyName = null;
    public long[] roamingConsortiumIds = null;
    public int status = 0;
    public java.lang.String[] wepKeys = null;
    public int wepTxKeyIndex = 0;

    public WifiConfiguration() {
    }

    public WifiConfiguration(android.net.wifi.WifiConfiguration a0) {
    }

    public void setSecurityParams(int a0) {
    }

    public void setMacRandomizationSetting(int a0) {
    }

    public int getMacRandomizationSetting() {
        return 0;
    }

    public android.net.MacAddress getRandomizedMacAddress() {
        return null;
    }

    public boolean isDppConfigurator() {
        return false;
    }

    public boolean isPasspoint() {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public java.lang.String getKey() {
        return null;
    }

    public void setIpConfiguration(android.net.IpConfiguration a0) {
    }

    public android.net.ProxyInfo getHttpProxy() {
        return null;
    }

    public void setHttpProxy(android.net.ProxyInfo a0) {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public class AuthAlgorithm {

        public static final int LEAP = 2;
        public static final int OPEN = 0;
        public static final int SAE = 3;
        public static final int SHARED = 1;
        public static final java.lang.String[] strings = null;
        public static final java.lang.String varName = "auth_alg";

        public AuthAlgorithm() {
        }
    }

    public class GroupCipher {

        public static final int CCMP = 3;
        public static final int GCMP_128 = 7;
        public static final int GCMP_256 = 5;
        public static final int SMS4 = 6;
        public static final int TKIP = 2;
        public static final int WEP104 = 1;
        public static final int WEP40 = 0;
        public static final java.lang.String[] strings = null;
        public static final java.lang.String varName = "group";

        public GroupCipher() {
        }
    }

    public class GroupMgmtCipher {

        public static final int BIP_CMAC_256 = 0;
        public static final int BIP_GMAC_128 = 1;
        public static final int BIP_GMAC_256 = 2;

        public GroupMgmtCipher() {
        }
    }

    public class KeyMgmt {

        public static final int DPP = 17;
        public static final int FILS_SHA256 = 15;
        public static final int FILS_SHA384 = 16;
        public static final int FT_EAP = 7;
        public static final int FT_PSK = 6;
        public static final int IEEE8021X = 3;
        public static final int NONE = 0;
        public static final int OSEN = 5;
        public static final int OWE = 9;
        public static final int SAE = 8;
        public static final int SUITE_B_192 = 10;
        public static final int WAPI_CERT = 14;
        public static final int WAPI_PSK = 13;
        public static final int WPA2_PSK = 4;
        public static final int WPA_EAP = 2;
        public static final int WPA_EAP_SHA256 = 12;
        public static final int WPA_PSK = 1;
        public static final int WPA_PSK_SHA256 = 11;
        public static final java.lang.String[] strings = null;
        public static final java.lang.String varName = "key_mgmt";

        public KeyMgmt() {
        }
    }

    public class PairwiseCipher {

        public static final int CCMP = 2;
        public static final int GCMP_128 = 5;
        public static final int GCMP_256 = 3;
        public static final int NONE = 0;
        public static final int SMS4 = 4;
        public static final int TKIP = 1;
        public static final java.lang.String[] strings = null;
        public static final java.lang.String varName = "pairwise";

        public PairwiseCipher() {
        }
    }

    public class Protocol {

        public static final int RSN = 1;
        public static final int WAPI = 3;
        public static final int WPA = 0;
        public static final java.lang.String[] strings = null;
        public static final java.lang.String varName = "proto";

        public Protocol() {
        }
    }

    public class Status {

        public static final int CURRENT = 0;
        public static final int DISABLED = 1;
        public static final int ENABLED = 2;
        public static final java.lang.String[] strings = null;

        public Status() {
        }
    }
}
