package android.net;

import java.io.FileDescriptor;
import java.io.IOException;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.Proxy;
import java.net.Socket;
import java.net.SocketException;
import java.net.URL;
import java.net.URLConnection;
import java.net.UnknownHostException;

import javax.net.SocketFactory;

/**
 * Minimal AOSP android.net.Network implementation. The VM exposes a single
 * logical network backed by the host stack; Network-bound operations therefore
 * delegate to the default host-backed implementations while preserving the
 * public AOSP method surface (openConnection / getSocketFactory / bindSocket /
 * getAllByName).
 */
public class Network {

    private final long networkHandle;

    public Network() {
        this(0L);
    }

    /** Match the framework's package-private constructor used by the VM. */
    public Network(int netId) {
        this(netId & 0xffffffffL);
    }

    public Network(long netId) {
        this.networkHandle = netId;
    }

    /** AOSP API 23 公开方法：返回网络标识句柄（供 netd/ConnectivityManager 调用）。 */
    public long getNetworkHandle() {
        return networkHandle;
    }

    /**
     * AOSP android.net.Network#openConnection(URL): opens a URLConnection
     * bound to this network. The VM has one logical network (host-backed), so
     * binding is a no-op and URL.openConnection() already uses that network.
     */
    public URLConnection openConnection(URL url) throws IOException {
        if (url == null) throw new NullPointerException("url == null");
        return url.openConnection();
    }

    /** AOSP API 30 overload: openConnection bound to this network via proxy. */
    public URLConnection openConnection(URL url, Proxy proxy) throws IOException {
        if (url == null) throw new NullPointerException("url == null");
        return proxy == null ? url.openConnection() : url.openConnection(proxy);
    }

    /** AOSP API 23: SocketFactory that creates sockets bound to this network. */
    public SocketFactory getSocketFactory() {
        return new NetworkSocketFactory(this);
    }

    /** AOSP API 23: resolve host names on this network. */
    public InetAddress[] getAllByName(String host) throws UnknownHostException {
        return InetAddress.getAllByName(host);
    }

    /** AOSP API 23: bind a socket to this network (single logical network). */
    public void bindSocket(Socket socket) throws IOException {
        if (socket == null) throw new NullPointerException("socket is null");
        if (socket.isClosed()) throw new SocketException("Socket is closed");
    }

    /** AOSP: bind a file descriptor to this network (single logical network). */
    public void bindSocket(FileDescriptor fd) throws IOException {
        if (fd == null) throw new NullPointerException("fd is null");
    }

    public void bindSocket(DatagramSocket socket) throws IOException {
        if (socket == null) throw new NullPointerException("socket is null");
        if (socket.isClosed()) throw new SocketException("Socket is closed");
    }

    @Override
    public int hashCode() {
        long h = networkHandle;
        return (int) (h ^ (h >>> 32));
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof Network
                && ((Network) other).networkHandle == networkHandle;
    }

    @Override
    public String toString() {
        return "Network " + networkHandle;
    }

    private static final class NetworkSocketFactory extends SocketFactory {
        private final Network network;

        NetworkSocketFactory(Network network) {
            this.network = network;
        }

        @Override
        public Socket createSocket() throws IOException {
            return new Socket();
        }

        @Override
        public Socket createSocket(String host, int port)
                throws IOException, UnknownHostException {
            Socket s = new Socket();
            s.connect(new java.net.InetSocketAddress(host, port));
            return s;
        }

        @Override
        public Socket createSocket(String host, int port,
                InetAddress localHost, int localPort)
                throws IOException, UnknownHostException {
            Socket s = createSocket();
            s.bind(localHost != null
                    ? new java.net.InetSocketAddress(localHost, localPort)
                    : new java.net.InetSocketAddress(0));
            s.connect(new java.net.InetSocketAddress(host, port));
            return s;
        }

        @Override
        public Socket createSocket(InetAddress host, int port) throws IOException {
            Socket s = createSocket();
            s.connect(new java.net.InetSocketAddress(host, port));
            return s;
        }

        @Override
        public Socket createSocket(InetAddress address, int port,
                InetAddress localAddress, int localPort) throws IOException {
            Socket s = createSocket();
            s.bind(localAddress != null
                    ? new java.net.InetSocketAddress(localAddress, localPort)
                    : new java.net.InetSocketAddress(0));
            s.connect(new java.net.InetSocketAddress(address, port));
            return s;
        }

        @Override
        public boolean equals(Object other) {
            return other instanceof NetworkSocketFactory
                    && network.equals(((NetworkSocketFactory) other).network);
        }

        @Override
        public int hashCode() {
            return network.hashCode();
        }

        @Override
        public String toString() {
            return "NetworkSocketFactory(" + network + ")";
        }
    }
}
