package java.net;

/**
 * VM seam for the address-family bootstrap/query natives used by InetAddress
 * and its implementation factory.
 */
final class VmInetAddress {
    private VmInetAddress() {
    }

    static native void init();

    static native boolean isIPv6Supported();
}
