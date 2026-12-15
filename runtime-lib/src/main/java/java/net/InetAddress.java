package java.net;

public class InetAddress {
    private final String host;

    InetAddress(String host) {
        this.host = host == null ? "" : host;
    }

    public static InetAddress getByName(String host) throws UnknownHostException {
        if (host == null) throw new UnknownHostException("null host");
        return new InetAddress(host);
    }

    public String getHostAddress() {
        return host;
    }

    public String getHostName() {
        return host;
    }
}
