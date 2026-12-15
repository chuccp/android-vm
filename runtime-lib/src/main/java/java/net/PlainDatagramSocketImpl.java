package java.net;

import java.io.IOException;
import java.util.Set;
import java.util.HashSet;
import sun.net.ext.ExtendedSocketOptions;
import static sun.net.ext.ExtendedSocketOptions.SOCK_DGRAM;

class PlainDatagramSocketImpl extends AbstractPlainDatagramSocketImpl
{
    static {
        init();
    }

    static final ExtendedSocketOptions extendedOptions =
            ExtendedSocketOptions.getInstance();

    protected <T> void setOption(SocketOption<T> name, T value) throws IOException {
        if (isClosed()) {
            throw new SocketException("Socket closed");
        }
        if (supportedOptions().contains(name)) {
            if (extendedOptions.isOptionSupported(name)) {
                extendedOptions.setOption(fd, name, value);
            } else {
                super.setOption(name, value);
            }
        } else {
            throw new UnsupportedOperationException("unsupported option");
        }
    }

    @SuppressWarnings("unchecked")
    protected <T> T getOption(SocketOption<T> name) throws IOException {
        if (isClosed()) {
            throw new SocketException("Socket closed");
        }
        if (supportedOptions().contains(name)) {
            if (extendedOptions.isOptionSupported(name)) {
                return (T) extendedOptions.getOption(fd, name);
            } else {
                return super.getOption(name);
            }
        } else {
            throw new UnsupportedOperationException("unsupported option");
        }
    }

    protected Set<SocketOption<?>> supportedOptions() {
        HashSet<SocketOption<?>> options = new HashSet<>(super.supportedOptions());
        options.addAll(ExtendedSocketOptions.options(SOCK_DGRAM));
        return options;
    }

    protected void socketSetOption(int opt, Object val) throws SocketException {
        if (opt == SocketOptions.SO_REUSEPORT &&
            !supportedOptions().contains(StandardSocketOptions.SO_REUSEPORT)) {
            throw new UnsupportedOperationException("unsupported option");
        }
        try {
            socketSetOption0(opt, val);
        } catch (SocketException se) {
            if (!connected)
                throw se;
        }
    }

    protected synchronized void bind0(int lport, InetAddress laddr)
        throws SocketException {
        VmPlainDatagramSocketImpl.bind0(this, lport, laddr);
    }

    protected void send0(DatagramPacket p) throws IOException {
        VmPlainDatagramSocketImpl.send0(this, p);
    }

    protected synchronized int peek(InetAddress i) throws IOException {
        return VmPlainDatagramSocketImpl.peek(this, i);
    }

    protected synchronized int peekData(DatagramPacket p) throws IOException {
        return VmPlainDatagramSocketImpl.peekData(this, p);
    }

    protected synchronized void receive0(DatagramPacket p)
        throws IOException {
        VmPlainDatagramSocketImpl.receive0(this, p);
    }

    protected void setTimeToLive(int ttl) throws IOException {
        VmPlainDatagramSocketImpl.setTimeToLive(this, ttl);
    }

    protected int getTimeToLive() throws IOException {
        return VmPlainDatagramSocketImpl.getTimeToLive(this);
    }

    @Deprecated
    protected void setTTL(byte ttl) throws IOException {
        VmPlainDatagramSocketImpl.setTTL(this, ttl);
    }

    @Deprecated
    protected byte getTTL() throws IOException {
        return VmPlainDatagramSocketImpl.getTTL(this);
    }

    protected void join(InetAddress inetaddr, NetworkInterface netIf)
        throws IOException {
        VmPlainDatagramSocketImpl.join(this, inetaddr, netIf);
    }

    protected void leave(InetAddress inetaddr, NetworkInterface netIf)
        throws IOException {
        VmPlainDatagramSocketImpl.leave(this, inetaddr, netIf);
    }

    protected void datagramSocketCreate() throws SocketException {
        VmPlainDatagramSocketImpl.datagramSocketCreate(this);
    }

    protected void datagramSocketClose() {
        VmPlainDatagramSocketImpl.datagramSocketClose(this);
    }

    protected void socketSetOption0(int opt, Object val)
        throws SocketException {
        VmPlainDatagramSocketImpl.socketSetOption0(this, opt, val);
    }

    protected Object socketGetOption(int opt) throws SocketException {
        return VmPlainDatagramSocketImpl.socketGetOption(this, opt);
    }

    protected void connect0(InetAddress address, int port) throws SocketException {
        VmPlainDatagramSocketImpl.connect0(this, address, port);
    }

    protected void disconnect0(int family) {
        VmPlainDatagramSocketImpl.disconnect0(this, family);
    }

    int dataAvailable() {
        return VmPlainDatagramSocketImpl.dataAvailable(this);
    }

    private static void init() {
        VmPlainDatagramSocketImpl.init();
    }
}
