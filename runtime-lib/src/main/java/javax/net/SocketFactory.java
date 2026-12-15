package javax.net;

import java.io.IOException;
import java.net.InetAddress;
import java.net.Socket;

public abstract class SocketFactory {
    private static SocketFactory sDefault;

    public static SocketFactory getDefault() {
        if (sDefault == null) {
            sDefault = new SocketFactory() {
                @Override
                public Socket createSocket() throws IOException {
                    return new Socket();
                }

                @Override
                public Socket createSocket(String host, int port) throws IOException {
                    return new Socket();
                }

                @Override
                public Socket createSocket(String host, int port, InetAddress localHost, int localPort)
                        throws IOException {
                    return new Socket();
                }

                @Override
                public Socket createSocket(InetAddress host, int port) throws IOException {
                    return new Socket();
                }

                @Override
                public Socket createSocket(InetAddress address, int port,
                                           InetAddress localAddress, int localPort) throws IOException {
                    return new Socket();
                }
            };
        }
        return sDefault;
    }

    public abstract Socket createSocket() throws IOException;

    public abstract Socket createSocket(String host, int port) throws IOException;

    public abstract Socket createSocket(String host, int port, InetAddress localHost, int localPort)
            throws IOException;

    public abstract Socket createSocket(InetAddress host, int port) throws IOException;

    public abstract Socket createSocket(InetAddress address, int port, InetAddress localAddress, int localPort)
            throws IOException;
}
