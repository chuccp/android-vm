package java.net;

public class InetSocketAddress extends SocketAddress {
    private final InetAddress address;
    private final String hostname;
    private final int port;

    public InetSocketAddress(String hostname, int port) {
        this.address = null;
        this.hostname = hostname == null ? "" : hostname;
        this.port = port;
    }

    public InetSocketAddress(InetAddress address, int port) {
        this.address = address;
        this.hostname = address == null ? null : address.getHostName();
        this.port = port;
    }

    public InetSocketAddress(int port) {
        this.address = null;
        this.hostname = null;
        this.port = port;
    }

    public static InetSocketAddress createUnresolved(String host, int port) {
        return new InetSocketAddress(host, port);
    }

    public InetAddress getAddress() {
        return address;
    }

    public String getHostName() {
        return hostname;
    }

    public String getHostString() {
        return hostname;
    }

    public int getPort() {
        return port;
    }

    public boolean isUnresolved() {
        return address == null;
    }

    @Override
    public boolean equals(Object other) {
        if (!(other instanceof InetSocketAddress)) return false;
        InetSocketAddress o = (InetSocketAddress) other;
        if (port != o.port) return false;
        if (address != null && o.address != null) return address.equals(o.address) || address.getHostAddress().equals(o.address.getHostAddress());
        if (hostname == null || o.hostname == null) return hostname == o.hostname;
        return hostname.equals(o.hostname);
    }

    @Override
    public int hashCode() {
        int result = 31 + port;
        if (address != null) result += address.hashCode();
        else if (hostname != null) result += hostname.hashCode();
        return result;
    }

    @Override
    public String toString() {
        return (hostname == null ? "unknown" : hostname) + ":" + port;
    }
}
