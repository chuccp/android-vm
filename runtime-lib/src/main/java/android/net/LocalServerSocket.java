package android.net;

import java.io.Closeable;
import java.io.FileDescriptor;
import java.io.IOException;

/** android.net.LocalServerSocket：基于宿主 AF_UNIX 的真实监听套接字。 */
public class LocalServerSocket implements Closeable {
    private int mFd = -1;
    private LocalSocketAddress mLocalAddress;
    private boolean mClosed;

    public LocalServerSocket(String name) throws IOException {
        if (name == null) throw new NullPointerException("name");
        int fd = VmHostLocalSocket.create(LocalSocket.SOCKET_STREAM);
        if (fd < 0) {
            throw new IOException("socket create failed");
        }
        try {
            VmHostLocalSocket.bind(fd, name, LocalSocketAddress.Namespace.ABSTRACT.ordinal());
            VmHostLocalSocket.listen(fd, 50);
        } catch (IOException e) {
            VmHostLocalSocket.close(fd);
            throw e;
        }
        mFd = fd;
        mLocalAddress = new LocalSocketAddress(name, LocalSocketAddress.Namespace.ABSTRACT);
    }

    public LocalServerSocket(FileDescriptor fd) throws IOException {
        if (fd == null) throw new NullPointerException("fd");
        int hostFd = VmHostLocalSocket.fdFromFileDescriptor(fd);
        if (hostFd < 0) {
            throw new IOException("Invalid file descriptor");
        }
        mFd = hostFd;
        try {
            String name = VmHostLocalSocket.socketName(hostFd, false);
            if (name != null && !name.isEmpty()) {
                mLocalAddress = new LocalSocketAddress(name, LocalSocketAddress.Namespace.ABSTRACT);
            }
        } catch (IOException ignored) {
        }
    }

    public LocalSocket accept() throws IOException {
        if (mClosed || mFd < 0) {
            throw new IOException("socket is closed");
        }
        int clientFd = VmHostLocalSocket.accept(mFd);
        return LocalSocket.fromAcceptedFd(clientFd, LocalSocket.SOCKET_STREAM, mLocalAddress);
    }

    public void close() throws IOException {
        if (mClosed) return;
        mClosed = true;
        int fd = mFd;
        mFd = -1;
        if (fd >= 0) {
            VmHostLocalSocket.close(fd);
        }
    }

    public FileDescriptor getFileDescriptor() {
        if (mFd < 0) return null;
        return VmHostLocalSocket.wrapFileDescriptor(mFd);
    }

    public LocalSocketAddress getLocalSocketAddress() {
        return mLocalAddress;
    }
}
