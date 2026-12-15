package java.net;

/** Guest socket placeholder for TLS adapters; network I/O is added separately. */
public class Socket {
    private boolean closed;

    public Socket() {
    }

    public void close() {
        closed = true;
    }

    public boolean isClosed() {
        return closed;
    }

    public InetAddress getInetAddress() {
        return null;
    }

    public int getPort() {
        return 0;
    }

    public void connect(SocketAddress endpoint, int timeout) throws java.io.IOException {
        throw new java.io.IOException("socket connect unavailable");
    }
}
