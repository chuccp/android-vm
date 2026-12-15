package java.net;

/** VM seam for the AbstractPlainSocketImpl reuse-port probe. */
final class VmAbstractPlainSocketImpl {
    private VmAbstractPlainSocketImpl() {
    }

    static native boolean isReusePortAvailable0();
}
