package android.net;

import java.io.FileDescriptor;
import java.io.IOException;

/** AF_UNIX 原生桥：LocalSocket/LocalServerSocket 的宿主文件描述符操作。 */
final class VmHostLocalSocket {
    private VmHostLocalSocket() {
    }

    static native int create(int socketType) throws IOException;

    static native void bind(int fd, String name, int namespace) throws IOException;

    static native void listen(int fd, int backlog) throws IOException;

    static native int accept(int fd) throws IOException;

    static native void connect(int fd, String name, int namespace, int timeoutMs)
            throws IOException;

    static native int read(int fd, byte[] buffer, int offset, int length, int timeoutMs)
            throws IOException;

    static final int MAX_ANCILLARY_FDS = 16;

    static native int readWithFds(int fd, byte[] buffer, int offset, int length,
            int timeoutMs, int[] ancillaryOut) throws IOException;

    static native void writeWithFds(int fd, byte[] buffer, int offset, int length,
            int[] fds) throws IOException;

    static native void write(int fd, byte[] buffer, int offset, int length) throws IOException;

    static native int available(int fd) throws IOException;

    static native void close(int fd);

    static native void shutdown(int fd, int how) throws IOException;

    static native void setBufferSize(int fd, int which, int size) throws IOException;

    static native int getBufferSize(int fd, int which) throws IOException;

    static native int[] peerCredentials(int fd) throws IOException;

    static native String socketName(int fd, boolean peer) throws IOException;

    static native FileDescriptor wrapFileDescriptor(int fd);

    static native int fdFromFileDescriptor(FileDescriptor fd);
}
