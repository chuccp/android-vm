package java.nio;

/** VM seam for bulk direct-buffer memory transfers. */
final class VmBuffer {
    private VmBuffer() {
    }

    static native void copyFromAddress(long address, byte[] dst, int offset, int length);
    static native void copyToAddress(long address, byte[] src, int offset, int length);
}
