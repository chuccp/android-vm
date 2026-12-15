package java.nio;

import java.io.FileDescriptor;

/** VM seam for MappedByteBuffer load/force natives. */
final class VmMappedByteBuffer {
    private VmMappedByteBuffer() {
    }

    static native boolean isLoaded0(
            MappedByteBuffer self, long address, long length, int pageCount);

    static native void load0(MappedByteBuffer self, long address, long length);

    static native void force0(
            MappedByteBuffer self, FileDescriptor fd, long address, long length);
}
