package java.net;

/** VM seam for the host network-interface query operations. */
final class VmNetworkInterface {
    private VmNetworkInterface() {
    }

    static native NetworkInterface[] getAll();

    static native NetworkInterface getByName0(String name);

    static native NetworkInterface getByIndex0(int index);

    static native NetworkInterface getByInetAddress0(InetAddress addr);

    static native boolean isUp0(String name, int ind);

    static native boolean isLoopback0(String name, int ind);

    static native boolean supportsMulticast0(String name, int ind);

    static native boolean isP2P0(String name, int ind);

    static native byte[] getMacAddr0(byte[] inAddr, String name, int ind);

    static native int getMTU0(String name, int ind);

    static native void init();
}
