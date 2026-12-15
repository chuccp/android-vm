package java.net;

/** VM seam for the IPv4 resolver/address-check operations. */
final class VmInet4AddressImpl {
    private VmInet4AddressImpl() {
    }

    static native String getLocalHostName(Inet4AddressImpl self);

    static native InetAddress[] lookupAllHostAddr(
            Inet4AddressImpl self, String hostname);

    static native String getHostByAddr(Inet4AddressImpl self, byte[] addr);

    static native boolean isReachable0(
            Inet4AddressImpl self, byte[] addr, int timeout,
            byte[] ifaddr, int ttl);
}
