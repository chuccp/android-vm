package android.os;

import java.io.File;
import java.io.FileDescriptor;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * Guest 侧 android.os.ParcelFileDescriptor（lib owner）。
 *
 * <p>方法签名与 C++ 侧已注册的 native 面一一对应（nativeOpen/nativeDup/
 * nativeWrapFd/nativeFromSocket/nativeFromDatagramSocket/nativeCreatePipe/
 * nativeCreateSocketPair/nativeGetFd/nativeGetStatSize/nativeCloseFd）。
 * 文件描述符包装为 FileDescriptor 对象，真实 fd 操作由 VM 的 POSIX 面承接。
 */
public class ParcelFileDescriptor implements java.io.Closeable {

    public static final int MODE_WORLD_READABLE = 0x00000001;
    public static final int MODE_WORLD_WRITEABLE = 0x00000002;
    public static final int MODE_READ_ONLY = 0x10000000;
    public static final int MODE_WRITE_ONLY = 0x20000000;
    public static final int MODE_READ_WRITE = 0x30000000;
    public static final int MODE_CREATE = 0x08000000;
    public static final int MODE_TRUNCATE = 0x04000000;
    public static final int MODE_APPEND = 0x02000000;

    private final FileDescriptor mFd;
    private boolean mClosed;

    public ParcelFileDescriptor(FileDescriptor fd) {
        mFd = fd;
    }

    public static native FileDescriptor nativeOpen(String name, int mode);

    public static native FileDescriptor nativeDup(FileDescriptor fd);

    public static native FileDescriptor nativeWrapFd(int fd);

    public static native FileDescriptor nativeFromSocket(Object socket);

    public static native FileDescriptor nativeFromDatagramSocket(Object socket);

    public static native FileDescriptor[] nativeCreatePipe();

    public static native FileDescriptor[] nativeCreateSocketPair();

    public static native int nativeGetFd(FileDescriptor fd);

    public static native long nativeGetStatSize(FileDescriptor fd);

    public static native void nativeCloseFd(int fd);

    public static ParcelFileDescriptor open(File file, int mode) throws FileNotFoundException {
        if (file == null) throw new FileNotFoundException("null file");
        FileDescriptor fd = nativeOpen(file.getPath(), mode);
        if (fd == null) throw new FileNotFoundException(file.getPath());
        return new ParcelFileDescriptor(fd);
    }

    public static ParcelFileDescriptor dup(FileDescriptor fd) throws IOException {
        FileDescriptor copy = nativeDup(fd);
        if (copy == null) throw new IOException("dup failed");
        return new ParcelFileDescriptor(copy);
    }

    public static ParcelFileDescriptor fromFd(int fd) throws IOException {
        FileDescriptor wrapped = nativeWrapFd(fd);
        if (wrapped == null) throw new IOException("fromFd failed");
        return new ParcelFileDescriptor(wrapped);
    }

    /** AOSP API 12+：接管调用方已打开的 fd（不再 dup，close 时关闭该 fd）。 */
    public static ParcelFileDescriptor adoptFd(int fd) {
        FileDescriptor wrapped = nativeWrapFd(fd);
        if (wrapped == null) {
            throw new IllegalArgumentException("Invalid fd: " + fd);
        }
        return new ParcelFileDescriptor(wrapped);
    }

    public ParcelFileDescriptor dup() throws IOException {
        return dup(mFd);
    }

    public static ParcelFileDescriptor[] createPipe() throws IOException {
        FileDescriptor[] fds = nativeCreatePipe();
        if (fds == null || fds.length < 2) throw new IOException("createPipe failed");
        return new ParcelFileDescriptor[] {
            new ParcelFileDescriptor(fds[0]), new ParcelFileDescriptor(fds[1])
        };
    }

    public static ParcelFileDescriptor[] createReliablePipe() throws IOException {
        return createPipe();
    }

    public static ParcelFileDescriptor[] createSocketPair() throws IOException {
        FileDescriptor[] fds = nativeCreateSocketPair();
        if (fds == null || fds.length < 2) throw new IOException("createSocketPair failed");
        return new ParcelFileDescriptor[] {
            new ParcelFileDescriptor(fds[0]), new ParcelFileDescriptor(fds[1])
        };
    }

    public int getFd() {
        return nativeGetFd(mFd);
    }

    public FileDescriptor getFileDescriptor() {
        return mFd;
    }

    /** AOSP API 12+：解除对 fd 的所有权并返回原始 fd；之后 close() 不再关闭它。 */
    public int detachFd() {
        if (mClosed) return -1;
        int fd = nativeGetFd(mFd);
        mClosed = true;
        return fd;
    }

    public long getStatSize() {
        return nativeGetStatSize(mFd);
    }

    public boolean canDetectErrors() {
        return false;
    }

    public void checkError() throws IOException {
    }

    @Override
    public void close() throws IOException {
        if (mClosed) return;
        mClosed = true;
        int fd = nativeGetFd(mFd);
        if (fd >= 0) nativeCloseFd(fd);
    }

    public static int parseMode(String mode) {
        if (mode == null) return MODE_READ_ONLY;
        int flag = 0;
        if (mode.indexOf('r') >= 0) flag |= MODE_READ_ONLY;
        if (mode.indexOf('w') >= 0) flag |= MODE_WRITE_ONLY | MODE_CREATE | MODE_TRUNCATE;
        if (mode.indexOf('a') >= 0) flag |= MODE_WRITE_ONLY | MODE_CREATE | MODE_APPEND;
        if (mode.indexOf('+') >= 0) {
            flag &= ~(MODE_READ_ONLY | MODE_WRITE_ONLY);
            flag |= MODE_READ_WRITE;
        }
        if (flag == 0) flag = MODE_READ_ONLY;
        return flag;
    }

    public static int parseMode(String mode, int defaultMode) {
        return mode == null ? defaultMode : parseMode(mode);
    }

    public class AutoCloseInputStream extends java.io.FileInputStream {


        public AutoCloseInputStream(android.os.ParcelFileDescriptor a0) {
            super((FileDescriptor) null);
        }

        public void close() {
        }

        public int read() {
            return 0;
        }

        public int read(byte[] a0) {
            return 0;
        }

        public int read(byte[] a0, int a1, int a2) {
            return 0;
        }
    }

    public class AutoCloseOutputStream extends java.io.FileOutputStream {


        public AutoCloseOutputStream(android.os.ParcelFileDescriptor a0) {
            super((FileDescriptor) null);
        }

        public void close() {
        }
    }
}
