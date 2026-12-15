package java.net;

/** VM seam for the AbstractPlainDatagramSocketImpl reuse-port probe. */
final class VmAbstractPlainDatagramSocketImpl {
    private VmAbstractPlainDatagramSocketImpl() {
    }

    static native boolean isReusePortAvailable0();
}
