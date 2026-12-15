package javax.net.ssl;

import java.io.IOException;
import java.net.InetAddress;
import java.net.Socket;

public abstract class SSLSocketFactory {
    public abstract String[] getDefaultCipherSuites();

    public abstract String[] getSupportedCipherSuites();

    public abstract Socket createSocket(Socket socket, String host, int port, boolean autoClose)
            throws IOException;

    public abstract Socket createSocket(String host, int port) throws IOException;

    public abstract Socket createSocket(String host, int port, InetAddress localHost, int localPort)
            throws IOException;

    public abstract Socket createSocket(InetAddress host, int port) throws IOException;

    public abstract Socket createSocket(
            InetAddress address, int port, InetAddress localAddress, int localPort)
            throws IOException;
}
