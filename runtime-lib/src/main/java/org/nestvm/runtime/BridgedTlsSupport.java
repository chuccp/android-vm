package org.nestvm.runtime;

import java.net.InetAddress;
import java.net.Socket;

import javax.net.ssl.BridgedSSLSocketFactory;
import javax.net.ssl.SSLSocketFactory;

/**
 * Bridge between android.* framework classes (compiled in the AGP pass against
 * android.jar) and the guest javax.net.ssl TLS bridge (compiled in the
 * java.base patch pass). Keeping the javax.net.ssl internals behind this
 * non-boot package avoids split-package visibility issues at compile time.
 */
public final class BridgedTlsSupport {

    private BridgedTlsSupport() {
    }

    public static SSLSocketFactory newSocketFactory() {
        return new BridgedSSLSocketFactory();
    }

    public static Socket createDeferredSocket(InetAddress address, int port, int timeoutMs) {
        return BridgedSSLSocketFactory.createDeferredSocket(address, port, timeoutMs);
    }

    public static void setDeferredHostname(Socket socket, String hostname) {
        BridgedSSLSocketFactory.setDeferredHostname(socket, hostname);
    }
}
