package java.net;

/** VM seam for the TCP socket implementation natives. */
final class VmPlainSocketImpl {
    private VmPlainSocketImpl() {
    }

    static native void socketCreate(PlainSocketImpl self, boolean isServer);

    static native void socketConnect(
            PlainSocketImpl self, InetAddress address, int port, int timeout);

    static native void socketBind(
            PlainSocketImpl self, InetAddress address, int port);

    static native void socketListen(PlainSocketImpl self, int count);

    static native void socketAccept(PlainSocketImpl self, SocketImpl s);

    static native int socketAvailable(PlainSocketImpl self);

    static native void socketClose0(
            PlainSocketImpl self, boolean useDeferredClose);

    static native void socketShutdown(PlainSocketImpl self, int howto);

    static native void initProto();

    static native void socketSetOption0(
            PlainSocketImpl self, int cmd, boolean on, Object value);

    static native int socketGetOption(
            PlainSocketImpl self, int opt, Object iaContainerObj);

    static native void socketSendUrgentData(
            PlainSocketImpl self, int data);
}
