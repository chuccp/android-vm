package java.net;

public class Proxy {
    public enum Type {
        DIRECT,
        HTTP,
        SOCKS
    }

    public static final Proxy NO_PROXY = new Proxy(Type.DIRECT, null);

    private final Type type;
    private final SocketAddress address;

    public Proxy(Type type, SocketAddress address) {
        this.type = type;
        this.address = address;
    }

    public Type type() {
        return type;
    }

    public SocketAddress address() {
        return address;
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof Proxy)) return false;
        Proxy o = (Proxy) other;
        return type == o.type && (address == null ? o.address == null : address.equals(o.address));
    }

    @Override
    public int hashCode() {
        return type.hashCode() * 31 + (address == null ? 0 : address.hashCode());
    }

    @Override
    public String toString() {
        return "Proxy[" + type + "]";
    }
}
