package android.net;

/** Capability snapshot associated with a guest Network. */
public final class NetworkCapabilities {
    public static final int TRANSPORT_CELLULAR = 0;
    public static final int TRANSPORT_WIFI = 1;
    public static final int TRANSPORT_BLUETOOTH = 2;
    public static final int TRANSPORT_ETHERNET = 3;
    public static final int TRANSPORT_VPN = 4;

    public NetworkCapabilities() {
    }

    public boolean hasCapability(int capability) {
        return capability == 12 || capability == 11 || capability == 13
                || capability == 14 || capability == 15 || capability == 16;
    }

    public boolean hasTransport(int transportType) {
        return transportType == TRANSPORT_WIFI;
    }

    public int[] getCapabilities() {
        return new int[] {12, 11, 13, 14, 15, 16};
    }

    public int[] getTransportTypes() {
        return new int[] {TRANSPORT_WIFI};
    }

    public int getLinkDownstreamBandwidthKbps() {
        return 100000;
    }

    public int getLinkUpstreamBandwidthKbps() {
        return 100000;
    }

    @Override
    public String toString() {
        return "NetworkCapabilities[WIFI, INTERNET, VALIDATED]";
    }
}
