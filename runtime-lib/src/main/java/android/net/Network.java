package android.net;

/**
 * Minimal AOSP android.net.Network identity type. The VM's connectivity
 * manager reports a single logical network; this object is only used as the
 * handle type by libraries that query the active network.
 */
public class Network {

    private final long networkHandle;

    public Network() {
        this(0L);
    }

    /** Match the framework's package-private constructor used by the VM. */
    public Network(int netId) {
        this(netId & 0xffffffffL);
    }

    public Network(long netId) {
        this.networkHandle = netId;
    }

    /** AOSP API 23 公开方法：返回网络标识句柄（供 netd/ConnectivityManager 调用）。 */
    public long getNetworkHandle() {
        return networkHandle;
    }

    @Override
    public int hashCode() {
        long h = networkHandle;
        return (int) (h ^ (h >>> 32));
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof Network
                && ((Network) other).networkHandle == networkHandle;
    }

    @Override
    public String toString() {
        return "Network " + networkHandle;
    }
}
