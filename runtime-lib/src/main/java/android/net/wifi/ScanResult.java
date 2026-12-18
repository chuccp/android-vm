package android.net.wifi;

/**
 * Guest 侧 android.net.wifi.ScanResult（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ScanResult implements android.os.Parcelable {

    public java.lang.String BSSID = null;
    public static final int CHANNEL_WIDTH_160MHZ = 3;
    public static final int CHANNEL_WIDTH_20MHZ = 0;
    public static final int CHANNEL_WIDTH_320MHZ = 5;
    public static final int CHANNEL_WIDTH_40MHZ = 1;
    public static final int CHANNEL_WIDTH_80MHZ = 2;
    public static final int CHANNEL_WIDTH_80MHZ_PLUS_MHZ = 4;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int PREAMBLE_EHT = 4;
    public static final int PREAMBLE_HE = 3;
    public static final int PREAMBLE_HT = 1;
    public static final int PREAMBLE_LEGACY = 0;
    public static final int PREAMBLE_VHT = 2;
    public java.lang.String SSID = null;
    public static final int UNSPECIFIED = -1;
    public static final int WIFI_BAND_24_GHZ = 1;
    public static final int WIFI_BAND_5_GHZ = 2;
    public static final int WIFI_BAND_60_GHZ = 16;
    public static final int WIFI_BAND_6_GHZ = 8;
    public static final int WIFI_STANDARD_11AC = 5;
    public static final int WIFI_STANDARD_11AD = 7;
    public static final int WIFI_STANDARD_11AX = 6;
    public static final int WIFI_STANDARD_11BE = 8;
    public static final int WIFI_STANDARD_11N = 4;
    public static final int WIFI_STANDARD_LEGACY = 1;
    public static final int WIFI_STANDARD_UNKNOWN = 0;
    public java.lang.String capabilities = null;
    public int centerFreq0 = 0;
    public int centerFreq1 = 0;
    public int channelWidth = 0;
    public int frequency = 0;
    public int level = 0;
    public java.lang.CharSequence operatorFriendlyName = null;
    public long timestamp = 0L;
    public java.lang.CharSequence venueName = null;

    public ScanResult() {
    }

    public ScanResult(android.net.wifi.ScanResult a0) {
    }

    public android.net.wifi.WifiSsid getWifiSsid() {
        return null;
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

    public int getWifiStandard() {
        return 0;
    }

    public boolean is80211mcResponder() {
        return false;
    }

    public boolean is80211azNtbResponder() {
        return false;
    }

    public boolean isPasspointNetwork() {
        return false;
    }

    public boolean isTwtResponder() {
        return false;
    }

    public static int convertChannelToFrequencyMhzIfSupported(int a0, int a1) {
        return 0;
    }

    public static int convertFrequencyMhzToChannelIfSupported(int a0) {
        return 0;
    }

    public java.util.List getInformationElements() {
        return null;
    }

    public int[] getSecurityTypes() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public class InformationElement implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public InformationElement() {
        }

        public InformationElement(int a0, int a1, byte[] a2) {
        }

        public InformationElement(android.net.wifi.ScanResult.InformationElement a0) {
        }

        public int getId() {
            return 0;
        }

        public int getIdExt() {
            return 0;
        }

        public java.nio.ByteBuffer getBytes() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }
}
