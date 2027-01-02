package android.net;

import java.io.Closeable;
import java.io.FileDescriptor;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** android.net.LocalSocket：基于宿主 AF_UNIX 的真实本地套接字实现。 */
public class LocalSocket implements Closeable {
    public static final int SOCKET_DGRAM = 1;
    public static final int SOCKET_SEQPACKET = 3;
    public static final int SOCKET_STREAM = 2;

    private int mFd = -1;
    private final int mSockType;
    private boolean mConnected;
    private boolean mBound;
    private boolean mClosed;
    private boolean mInputShutdown;
    private boolean mOutputShutdown;
    private int mSoTimeout;
    private LocalSocketAddress mLocalAddress;
    private LocalSocketAddress mRemoteAddress;
    private InputStream mInputStream;
    private OutputStream mOutputStream;
    private FileDescriptor[] mAncillaryFds;
    private FileDescriptor[] mFdsForSend;

    public LocalSocket() {
        this(SOCKET_STREAM);
    }

    public LocalSocket(int sockType) {
        if (sockType != SOCKET_DGRAM && sockType != SOCKET_STREAM
                && sockType != SOCKET_SEQPACKET) {
            throw new IllegalArgumentException("unknown socket type " + sockType);
        }
        this.mSockType = sockType;
    }

    static LocalSocket fromAcceptedFd(int fd, int sockType, LocalSocketAddress localAddress) {
        LocalSocket socket = new LocalSocket(sockType);
        socket.mFd = fd;
        socket.mConnected = true;
        if (localAddress != null) {
            socket.mLocalAddress = localAddress;
            socket.mBound = true;
        }
        return socket;
    }

    private void ensureFd() throws IOException {
        if (mClosed) {
            throw new IOException("socket is closed");
        }
        if (mFd < 0) {
            mFd = VmHostLocalSocket.create(mSockType);
            if (mFd < 0) {
                throw new IOException("socket create failed");
            }
        }
    }

    private static void checkAddress(LocalSocketAddress endpoint) {
        if (endpoint == null) throw new NullPointerException("endpoint");
        if (endpoint.getName() == null) throw new NullPointerException("endpoint name");
    }

    private void updateAncillaryFds(int[] raw) {
        if (raw == null || raw.length == 0 || raw[0] <= 0) {
            mAncillaryFds = null;
            return;
        }
        int count = Math.min(raw[0], raw.length - 1);
        FileDescriptor[] fds = new FileDescriptor[count];
        for (int i = 0; i < count; i++) {
            fds[i] = VmHostLocalSocket.wrapFileDescriptor(raw[i + 1]);
        }
        mAncillaryFds = fds;
    }

    private int[] pendingSendFds() throws IOException {
        FileDescriptor[] pending = mFdsForSend;
        if (pending == null) return null;
        mFdsForSend = null;
        if (pending.length == 0) return new int[0];
        int[] fds = new int[pending.length];
        for (int i = 0; i < pending.length; i++) {
            if (pending[i] == null) {
                throw new IOException("null file descriptor for send");
            }
            int hostfd = VmHostLocalSocket.fdFromFileDescriptor(pending[i]);
            if (hostfd < 0) {
                throw new IOException("invalid file descriptor for send");
            }
            fds[i] = hostfd;
        }
        return fds;
    }

    public void bind(LocalSocketAddress endpoint) throws IOException {
        checkAddress(endpoint);
        ensureFd();
        VmHostLocalSocket.bind(mFd, endpoint.getName(),
                endpoint.getNamespace().ordinal());
        mBound = true;
        mLocalAddress = endpoint;
    }

    public void connect(LocalSocketAddress endpoint) throws IOException {
        connect(endpoint, 0);
    }

    public void connect(LocalSocketAddress endpoint, int timeout) throws IOException {
        checkAddress(endpoint);
        if (timeout < 0) {
            throw new IllegalArgumentException("timeout < 0");
        }
        ensureFd();
        VmHostLocalSocket.connect(mFd, endpoint.getName(),
                endpoint.getNamespace().ordinal(), timeout);
        mConnected = true;
        mRemoteAddress = endpoint;
        try {
            String localName = VmHostLocalSocket.socketName(mFd, false);
            if (localName != null && !localName.isEmpty()) {
                mLocalAddress = new LocalSocketAddress(localName,
                        endpoint.getNamespace());
                mBound = true;
            }
        } catch (IOException ignored) {
        }
    }

    public InputStream getInputStream() throws IOException {
        if (mClosed) {
            throw new IOException("socket is closed");
        }
        if (mInputStream == null) {
            mInputStream = new LocalSocketInputStream();
        }
        return mInputStream;
    }

    public OutputStream getOutputStream() throws IOException {
        if (mClosed) {
            throw new IOException("socket is closed");
        }
        if (mOutputStream == null) {
            mOutputStream = new LocalSocketOutputStream();
        }
        return mOutputStream;
    }

    public void close() throws IOException {
        if (mClosed) return;
        mClosed = true;
        mConnected = false;
        mBound = false;
        int fd = mFd;
        mFd = -1;
        if (fd >= 0) {
            VmHostLocalSocket.close(fd);
        }
    }

    public void shutdownInput() throws IOException {
        if (mInputShutdown) return;
        if (mFd >= 0) {
            VmHostLocalSocket.shutdown(mFd, 0);
        }
        mInputShutdown = true;
    }

    public void shutdownOutput() throws IOException {
        if (mOutputShutdown) return;
        if (mFd >= 0) {
            VmHostLocalSocket.shutdown(mFd, 1);
        }
        mOutputShutdown = true;
    }

    public void setReceiveBufferSize(int size) throws IOException {
        if (mFd < 0) throw new IOException("socket is closed");
        VmHostLocalSocket.setBufferSize(mFd, 0, size);
        getReceiveBufferSize();
    }

    public int getReceiveBufferSize() throws IOException {
        if (mFd < 0) throw new IOException("socket is closed");
        return VmHostLocalSocket.getBufferSize(mFd, 0);
    }

    public void setSendBufferSize(int size) throws IOException {
        if (mFd < 0) throw new IOException("socket is closed");
        VmHostLocalSocket.setBufferSize(mFd, 1, size);
        getSendBufferSize();
    }

    public int getSendBufferSize() throws IOException {
        if (mFd < 0) throw new IOException("socket is closed");
        return VmHostLocalSocket.getBufferSize(mFd, 1);
    }

    public void setSoTimeout(int timeout) throws IOException {
        if (timeout < 0) {
            throw new IllegalArgumentException("timeout < 0");
        }
        this.mSoTimeout = timeout;
    }

    public int getSoTimeout() throws IOException {
        return mSoTimeout;
    }

    public LocalSocketAddress getLocalSocketAddress() {
        if (mLocalAddress == null && mFd >= 0) {
            try {
                String name = VmHostLocalSocket.socketName(mFd, false);
                if (name != null && !name.isEmpty()) {
                    mLocalAddress = new LocalSocketAddress(name);
                }
            } catch (IOException ignored) {
            }
        }
        return mLocalAddress;
    }

    public LocalSocketAddress getRemoteSocketAddress() {
        if (mRemoteAddress == null && mFd >= 0 && mConnected) {
            try {
                String name = VmHostLocalSocket.socketName(mFd, true);
                if (name != null && !name.isEmpty()) {
                    mRemoteAddress = new LocalSocketAddress(name);
                }
            } catch (IOException ignored) {
            }
        }
        return mRemoteAddress;
    }

    public void setFileDescriptorsForSend(FileDescriptor[] fds) {
        mFdsForSend = fds == null ? null : fds.clone();
    }

    public FileDescriptor[] getAncillaryFileDescriptors() throws IOException {
        return mAncillaryFds;
    }

    public Credentials getPeerCredentials() throws IOException {
        if (mFd < 0) throw new IOException("socket is closed");
        int[] creds = VmHostLocalSocket.peerCredentials(mFd);
        if (creds == null || creds.length < 3) {
            throw new IOException("peer credentials unavailable");
        }
        return new Credentials(creds[0], creds[1], creds[2]);
    }

    public FileDescriptor getFileDescriptor() {
        if (mFd < 0) return null;
        return VmHostLocalSocket.wrapFileDescriptor(mFd);
    }

    public synchronized boolean isConnected() {
        return mConnected;
    }

    public boolean isClosed() {
        return mClosed;
    }

    public synchronized boolean isBound() {
        return mBound;
    }

    public boolean isOutputShutdown() {
        return mOutputShutdown;
    }

    public boolean isInputShutdown() {
        return mInputShutdown;
    }

    @Override
    public String toString() {
        return "LocalSocket[fd=" + mFd + ", connected=" + mConnected + ", closed=" + mClosed + "]";
    }

    private final class LocalSocketInputStream extends InputStream {
        private final byte[] mSingle = new byte[1];

        @Override
        public int read() throws IOException {
            int n = read(mSingle, 0, 1);
            return n <= 0 ? -1 : (mSingle[0] & 0xff);
        }

        @Override
        public int read(byte[] buffer) throws IOException {
            return read(buffer, 0, buffer.length);
        }

        @Override
        public int read(byte[] buffer, int offset, int length) throws IOException {
            if (buffer == null) throw new NullPointerException("buffer");
            if (offset < 0 || length < 0 || offset > buffer.length - length) {
                throw new IndexOutOfBoundsException();
            }
            if (length == 0) return 0;
            if (mClosed || mFd < 0) throw new IOException("socket is closed");
            if (mInputShutdown) return -1;
            int[] ancillary = new int[VmHostLocalSocket.MAX_ANCILLARY_FDS + 1];
            int n = VmHostLocalSocket.readWithFds(
                    mFd, buffer, offset, length, mSoTimeout, ancillary);
            updateAncillaryFds(ancillary);
            return n == 0 ? -1 : n;
        }

        @Override
        public int available() throws IOException {
            if (mClosed || mFd < 0) return 0;
            return VmHostLocalSocket.available(mFd);
        }

        @Override
        public void close() throws IOException {
            shutdownInput();
        }
    }

    private final class LocalSocketOutputStream extends OutputStream {
        @Override
        public void write(int b) throws IOException {
            byte[] one = new byte[] {(byte) b};
            write(one, 0, 1);
        }

        @Override
        public void write(byte[] buffer) throws IOException {
            write(buffer, 0, buffer.length);
        }

        @Override
        public void write(byte[] buffer, int offset, int length) throws IOException {
            if (buffer == null) throw new NullPointerException("buffer");
            if (offset < 0 || length < 0 || offset > buffer.length - length) {
                throw new IndexOutOfBoundsException();
            }
            if (length == 0) return;
            if (mClosed || mFd < 0) throw new IOException("socket is closed");
            if (mOutputShutdown) throw new IOException("socket output is shutdown");
            int[] fds = pendingSendFds();
            if (fds != null) {
                VmHostLocalSocket.writeWithFds(mFd, buffer, offset, length, fds);
            } else {
                VmHostLocalSocket.write(mFd, buffer, offset, length);
            }
        }

        @Override
        public void close() throws IOException {
            shutdownOutput();
        }
    }
}
