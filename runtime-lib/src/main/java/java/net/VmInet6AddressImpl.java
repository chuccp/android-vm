package java.net;

/** VM seam for the IPv6 resolver/address-check operations. */
final class VmInet6AddressImpl {
    private VmInet6AddressImpl() {
    }

    static native String getLocalHostName(Inet6AddressImpl self);

    static native InetAddress[] lookupAllHostAddr(
            Inet6AddressImpl self, String hostname);

    static native String getHostByAddr(Inet6AddressImpl self, byte[] addr);

    static native boolean isReachable0(
            Inet6AddressImpl self, byte[] addr, int scope, int timeout,
            byte[] inf, int ttl, int ifScope);
}
