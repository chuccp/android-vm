package java.net;

/** VM seam for Inet6Address class initialization. */
final class VmInet6Address {
    private VmInet6Address() {
    }

    static native void init();
}
