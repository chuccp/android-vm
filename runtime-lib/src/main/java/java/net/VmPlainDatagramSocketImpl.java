package java.net;

/** VM seam for the UDP socket implementation natives. */
final class VmPlainDatagramSocketImpl {
    private VmPlainDatagramSocketImpl() {
    }

    static native void bind0(
            PlainDatagramSocketImpl self, int lport, InetAddress laddr);

    static native void send0(
            PlainDatagramSocketImpl self, DatagramPacket p);

    static native int peek(PlainDatagramSocketImpl self, InetAddress i);

    static native int peekData(
            PlainDatagramSocketImpl self, DatagramPacket p);

    static native void receive0(
            PlainDatagramSocketImpl self, DatagramPacket p);

    static native void setTimeToLive(PlainDatagramSocketImpl self, int ttl);

    static native int getTimeToLive(PlainDatagramSocketImpl self);

    static native void setTTL(PlainDatagramSocketImpl self, byte ttl);

    static native byte getTTL(PlainDatagramSocketImpl self);

    static native void join(
            PlainDatagramSocketImpl self, InetAddress inetaddr,
            NetworkInterface netIf);

    static native void leave(
            PlainDatagramSocketImpl self, InetAddress inetaddr,
            NetworkInterface netIf);

    static native void datagramSocketCreate(PlainDatagramSocketImpl self);

    static native void datagramSocketClose(PlainDatagramSocketImpl self);

    static native void socketSetOption0(
            PlainDatagramSocketImpl self, int opt, Object val);

    static native Object socketGetOption(
            PlainDatagramSocketImpl self, int opt);

    static native void connect0(
            PlainDatagramSocketImpl self, InetAddress address, int port);

    static native void disconnect0(PlainDatagramSocketImpl self, int family);

    static native int dataAvailable(PlainDatagramSocketImpl self);

    static native void init();
}
