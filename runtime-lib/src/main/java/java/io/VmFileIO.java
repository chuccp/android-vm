package java.io;

/**
 * Narrow VM seam for java.io file descriptor and stream operations.
 *
 * <p>Public state and lifecycle stay in FileDescriptor, FileInputStream,
 * FileOutputStream and FileCleanable. This class only carries their native
 * operations.
 */
final class VmFileIO {
    private VmFileIO() {
    }

    static native void fileDescriptorInitIDs();

    static native void fileDescriptorClose0(FileDescriptor fd);

    static native void fileDescriptorSync(FileDescriptor fd);

    static native long fileDescriptorGetHandle(int d);

    static native boolean fileDescriptorGetAppend(int fd);

    static native void fileInputStreamInitIDs();

    static native void fileInputStreamOpen0(FileInputStream stream, String name);

    static native int fileInputStreamRead0(FileInputStream stream);

    static native int fileInputStreamReadBytes(
            FileInputStream stream, byte[] b, int off, int len);

    static native long fileInputStreamSkip0(FileInputStream stream, long n);

    static native int fileInputStreamAvailable0(FileInputStream stream);

    static native void fileOutputStreamInitIDs();

    static native void fileOutputStreamOpen0(
            FileOutputStream stream, String name, boolean append);

    static native void fileOutputStreamWrite(
            FileOutputStream stream, int b, boolean append);

    static native void fileOutputStreamWriteBytes(
            FileOutputStream stream, byte[] b, int off, int len, boolean append);

    static native void fileCleanableCleanupClose0(int fd, long handle);

    static native boolean randomAccessPrepare(String path, boolean writable);

    static native FileDescriptor randomAccessGetFD(String path, boolean writable);

    static native void randomAccessSeekFd(FileDescriptor fd, long position);

    static native long randomAccessSize(String path);

    static native int randomAccessReadAt(
            String path, long position, byte[] target, int offset, int length);

    static native int randomAccessWriteAt(
            String path, long position, byte[] source, int offset, int length);

    static native void randomAccessSetLength(String path, long length);
}
