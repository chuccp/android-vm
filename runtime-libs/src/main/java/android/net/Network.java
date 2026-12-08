package android.net;

/** Network identity value returned by ConnectivityManager. */
public class Network {
    private final int netId;

    public Network() {
        this(1);
    }

    public Network(int netId) {
        this.netId = netId;
    }

    public long getNetworkHandle() {
        return 0x100000000L + netId;
    }

    @Override
    public boolean equals(Object other) {
        return this == other;
    }

    @Override
    public int hashCode() {
        return System.identityHashCode(this);
    }

    @Override
    public String toString() {
        return "Network(" + netId + ")";
    }
}
