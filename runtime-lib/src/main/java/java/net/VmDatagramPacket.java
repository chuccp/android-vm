package java.net;

/** VM seam for DatagramPacket class initialization. */
final class VmDatagramPacket {
    private VmDatagramPacket() {
    }

    static native void init();
}
