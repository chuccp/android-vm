package android.os;

import java.io.Closeable;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * Parcel-file-descriptor wrapper backed by the host process file descriptor
 * table. Pipe, file, duplicate and socket-pair operations use the same kernel
 * descriptors consumed by FileInputStream and FileOutputStream.
 */
public class ParcelFileDescriptor implements Parcelable, Closeable {
    public static final int MODE_WORLD_READABLE = 0x00000001;
    public static final int MODE_WORLD_WRITEABLE = 0x00000002;
    public static final int MODE_APPEND = 0x02000000;
    public static final int MODE_TRUNCATE = 0x04000000;
    public static final int MODE_CREATE = 0x08000000;
    public static final int MODE_READ_ONLY = 0x10000000;
    public static final int MODE_WRITE_ONLY = 0x20000000;
    public static final int MODE_READ_WRITE = 0x30000000;

    public static final Parcelable.Creator<ParcelFileDescriptor> CREATOR = null;

    private final FileDescriptor mFd;
    private boolean closed;
    private boolean detached;

    public ParcelFileDescriptor(FileDescriptor fd) {
        if (fd == null) throw new NullPointerException("fd");
        mFd = fd;
    }

    public static ParcelFileDescriptor open(File file, int mode)
            throws FileNotFoundException {
        if (file == null) throw new NullPointerException("file");
        try {
            return new ParcelFileDescriptor(nativeOpen(file.getPath(), mode));
        } catch (FileNotFoundException failure) {
            throw failure;
        } catch (IOException failure) {
            FileNotFoundException wrapped =
                    new FileNotFoundException(failure.getMessage());
            wrapped.initCause(failure);
            throw wrapped;
        }
    }

    public static ParcelFileDescriptor dup(FileDescriptor orig) throws IOException {
        if (orig == null) throw new NullPointerException("orig");
        return new ParcelFileDescriptor(nativeDup(orig));
    }

    public ParcelFileDescriptor dup() throws IOException {
        ensureOpen();
        return dup(mFd);
    }

    public static ParcelFileDescriptor adoptFd(int fd) {
        if (fd < 0) throw new IllegalArgumentException("Invalid fd: " + fd);
        return new ParcelFileDescriptor(nativeWrapFd(fd));
    }

    public static ParcelFileDescriptor fromFd(int fd) throws IOException {
        if (fd < 0) throw new IOException("Invalid fd: " + fd);
        return new ParcelFileDescriptor(nativeWrapFd(fd));
    }

    public static ParcelFileDescriptor fromSocket(java.net.Socket socket) {
        if (socket == null) throw new NullPointerException("socket");
        return new ParcelFileDescriptor(nativeFromSocket(socket));
    }

    public static ParcelFileDescriptor fromDatagramSocket(java.net.DatagramSocket socket) {
        if (socket == null) throw new NullPointerException("socket");
        return new ParcelFileDescriptor(nativeFromDatagramSocket(socket));
    }

    public static ParcelFileDescriptor[] createPipe() throws IOException {
        return wrapPair(nativeCreatePipe());
    }

    public static ParcelFileDescriptor[] createReliablePipe() throws IOException {
        return createPipe();
    }

    public static ParcelFileDescriptor[] createSocketPair() throws IOException {
        return wrapPair(nativeCreateSocketPair());
    }

    public static ParcelFileDescriptor[] createReliableSocketPair() throws IOException {
        return createSocketPair();
    }

    public static int parseMode(String mode) {
        if ("r".equals(mode)) return MODE_READ_ONLY;
        if ("w".equals(mode) || "wt".equals(mode)) return MODE_WRITE_ONLY | MODE_CREATE;
        if ("wa".equals(mode)) return MODE_WRITE_ONLY | MODE_CREATE | MODE_APPEND;
        if ("rw".equals(mode)) return MODE_READ_WRITE | MODE_CREATE;
        if ("rwt".equals(mode)) {
            return MODE_READ_WRITE | MODE_CREATE | MODE_TRUNCATE;
        }
        throw new IllegalArgumentException("Bad mode '" + mode + "'");
    }

    public FileDescriptor getFileDescriptor() {
        return mFd;
    }

    public int getFd() {
        if (closed || detached) return -1;
        return nativeGetFd(mFd);
    }

    public long getStatSize() {
        if (closed || detached) return -1L;
        return nativeGetStatSize(mFd);
    }

    public boolean canDetectErrors() {
        return false;
    }

    public void checkError() throws IOException {
        ensureOpen();
    }

    public void closeWithError(String msg) throws IOException {
        close();
    }

    @Override
    public void close() throws IOException {
        if (closed) return;
        closed = true;
        if (!detached) nativeCloseFd(mFd);
    }

    public int detachFd() {
        if (detached) throw new IllegalStateException("Already detached");
        ensureOpen();
        int fd = nativeGetFd(mFd);
        detached = true;
        return fd;
    }

    @Override
    protected void finalize() throws Throwable {
        try {
            close();
        } finally {
            super.finalize();
        }
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeFileDescriptor(mFd);
    }

    private void ensureOpen() {
        if (closed || detached) throw new IllegalStateException("Already closed");
    }

    private static ParcelFileDescriptor[] wrapPair(FileDescriptor[] descriptors)
            throws IOException {
        if (descriptors == null || descriptors.length != 2) {
            throw new IOException("Native descriptor pair unavailable");
        }
        return new ParcelFileDescriptor[] {
                new ParcelFileDescriptor(descriptors[0]),
                new ParcelFileDescriptor(descriptors[1])
        };
    }

    private static native FileDescriptor nativeOpen(String path, int mode)
            throws IOException;
    private static native FileDescriptor nativeDup(FileDescriptor fd) throws IOException;
    private static native FileDescriptor nativeWrapFd(int fd);
    private static native FileDescriptor nativeFromSocket(Object socket);
    private static native FileDescriptor nativeFromDatagramSocket(Object socket);
    private static native FileDescriptor[] nativeCreatePipe() throws IOException;
    private static native FileDescriptor[] nativeCreateSocketPair() throws IOException;
    private static native int nativeGetFd(FileDescriptor fd);
    private static native long nativeGetStatSize(FileDescriptor fd);
    private static native void nativeCloseFd(FileDescriptor fd) throws IOException;
}
