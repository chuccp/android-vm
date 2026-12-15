package java.nio.channels;

import java.nio.MappedByteBuffer;

/** VM seam for FileChannel memory mapping. */
final class VmFileChannel {
    private VmFileChannel() {
    }

    static native MappedByteBuffer nativeMap(
            String path, boolean writable, long position, long size);
}
