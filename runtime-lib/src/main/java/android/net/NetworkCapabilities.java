package android.net;

/**
 * Guest side android.net.NetworkCapabilities following AOSP capability/transport
 * bitmask semantics. VM creates capabilities through ConnectivityManager which
 * populates the single logical host-backed network.
 */
public class NetworkCapabilities {
    public static final int TRANSPORT_CELLULAR = 0;
    public static final int TRANSPORT_WIFI = 1;
    public static final int TRANSPORT_BLUETOOTH = 2;
    public static final int TRANSPORT_ETHERNET = 3;
    public static final int TRANSPORT_VPN = 4;
    public static final int TRANSPORT_WIFI_AWARE = 5;
    public static final int TRANSPORT_LOWPAN = 6;

    public static final int NET_CAPABILITY_MMS = 0;
    public static final int NET_CAPABILITY_SUPL = 1;
    public static final int NET_CAPABILITY_DUN = 2;
    public static final int NET_CAPABILITY_FOTA = 3;
    public static final int NET_CAPABILITY_IMS = 4;
    public static final int NET_CAPABILITY_CBS = 5;
    public static final int NET_CAPABILITY_WIFI_P2P = 6;
    public static final int NET_CAPABILITY_IA = 7;
    public static final int NET_CAPABILITY_RCS = 8;
    public static final int NET_CAPABILITY_XCAP = 9;
    public static final int NET_CAPABILITY_EIMS = 10;
    public static final int NET_CAPABILITY_NOT_METERED = 11;
    public static final int NET_CAPABILITY_INTERNET = 12;
    public static final int NET_CAPABILITY_NOT_RESTRICTED = 13;
    public static final int NET_CAPABILITY_TRUSTED = 14;
    public static final int NET_CAPABILITY_NOT_VPN = 15;
    public static final int NET_CAPABILITY_VALIDATED = 16;
    public static final int NET_CAPABILITY_CAPTIVE_PORTAL = 17;
    public static final int NET_CAPABILITY_NOT_ROAMING = 18;
    public static final int NET_CAPABILITY_FOREGROUND = 19;
    public static final int NET_CAPABILITY_NOT_CONGESTED = 20;
    public static final int NET_CAPABILITY_NOT_SUSPENDED = 21;
    public static final int NET_CAPABILITY_OEM_PAID = 22;
    public static final int NET_CAPABILITY_OEM_PRIVATE = 23;

    private long transports;
    private long capabilities;
    private int upBandwidthKbps = 100000;
    private int downBandwidthKbps = 100000;

    public NetworkCapabilities() {
    }

    public NetworkCapabilities(NetworkCapabilities other) {
        if (other != null) {
            transports = other.transports;
            capabilities = other.capabilities;
            upBandwidthKbps = other.upBandwidthKbps;
            downBandwidthKbps = other.downBandwidthKbps;
        }
    }

    public boolean hasCapability(int capability) {
        if (capability < 0 || capability >= 64) return false;
        return (capabilities & (1L << capability)) != 0;
    }

    public boolean hasTransport(int transportType) {
        if (transportType < 0 || transportType >= 64) return false;
        return (transports & (1L << transportType)) != 0;
    }

    public void addCapability(int capability) {
        if (capability >= 0 && capability < 64) capabilities |= (1L << capability);
    }

    public void removeCapability(int capability) {
        if (capability >= 0 && capability < 64) capabilities &= ~(1L << capability);
    }

    public void addTransportType(int transportType) {
        if (transportType >= 0 && transportType < 64) transports |= (1L << transportType);
    }

    public void removeTransportType(int transportType) {
        if (transportType >= 0 && transportType < 64) transports &= ~(1L << transportType);
    }

    public int[] getCapabilities() {
        int count = 0;
        for (int i = 0; i < 64; i++) if ((capabilities & (1L << i)) != 0) count++;
        int[] out = new int[count];
        int k = 0;
        for (int i = 0; i < 64; i++) if ((capabilities & (1L << i)) != 0) out[k++] = i;
        return out;
    }

    public int[] getTransportTypes() {
        int count = 0;
        for (int i = 0; i < 64; i++) if ((transports & (1L << i)) != 0) count++;
        int[] out = new int[count];
        int k = 0;
        for (int i = 0; i < 64; i++) if ((transports & (1L << i)) != 0) out[k++] = i;
        return out;
    }

    public int getLinkUpstreamBandwidthKbps() {
        return upBandwidthKbps;
    }

    public int getLinkDownstreamBandwidthKbps() {
        return downBandwidthKbps;
    }

    public void setLinkUpstreamBandwidthKbps(int bw) {
        upBandwidthKbps = bw;
    }

    public void setLinkDownstreamBandwidthKbps(int bw) {
        downBandwidthKbps = bw;
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof NetworkCapabilities)) return false;
        NetworkCapabilities other = (NetworkCapabilities) o;
        return transports == other.transports && capabilities == other.capabilities
                && upBandwidthKbps == other.upBandwidthKbps
                && downBandwidthKbps == other.downBandwidthKbps;
    }

    @Override
    public int hashCode() {
        int h = (int) (transports ^ (transports >>> 32));
        h = 31 * h + (int) (capabilities ^ (capabilities >>> 32));
        h = 31 * h + upBandwidthKbps;
        return 31 * h + downBandwidthKbps;
    }

    @Override
    public String toString() {
        StringBuilder sb = new StringBuilder("[ Transports: ");
        boolean first = true;
        for (int i = 0; i < 64; i++) {
            if ((transports & (1L << i)) != 0) {
                if (!first) sb.append('|');
                sb.append("TRANSPORT_").append(i);
                first = false;
            }
        }
        return sb.append(" Capabilities: ").append(capabilities).append(']').toString();
    }
}
