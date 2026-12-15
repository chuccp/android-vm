package java.net;

/** VM seam for Inet4Address class initialization. */
final class VmInet4Address {
    private VmInet4Address() {
    }

    static native void init();
}
