package android.net.wifi;

/** Read-only Wi-Fi snapshot attached to a guest WifiManager. */
public class WifiInfo {
    public WifiInfo() {
    }

    public String getSSID() {
        return "\"DexVmWifi\"";
    }

    public String getBSSID() {
        return "02:00:00:00:00:00";
    }

    public String getMacAddress() {
        return "02:00:00:00:00:00";
    }

    public int getNetworkId() {
        return -1;
    }

    public int getRssi() {
        return -55;
    }

    public int getLinkSpeed() {
        return 866;
    }

    public int getFrequency() {
        return 5180;
    }

    @Override
    public String toString() {
        return "WifiInfo{SSID=\"DexVmWifi\", BSSID=02:00:00:00:00:00}";
    }
}
