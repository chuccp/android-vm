package android.net.ssl;

import com.android.org.conscrypt.OpenSSLSocketImpl;
import javax.net.ssl.SSLException;
import javax.net.ssl.SSLSocket;

/**
 * Android 10+ {@code android.net.ssl.SSLSockets} 投影。
 *
 * 真实实现委托给 conscrypt OpenSSLSocketImpl；本 VM 的 TLS 由宿主桥接承载，
 * {@code javax.net.ssl.BridgedSSLSocket} 继承 OpenSSLSocketImpl，因此
 * OkHttp Android10Platform 的 isSupportedSocket / setUseSessionTickets 走通。
 */
public final class SSLSockets {
    private SSLSockets() {
    }

    public static boolean isSupportedSocket(SSLSocket socket) {
        return socket instanceof OpenSSLSocketImpl;
    }

    public static void setUseSessionTickets(SSLSocket socket, boolean useSessionTickets) {
        if (!(socket instanceof OpenSSLSocketImpl)) {
            throw new IllegalArgumentException("Socket is not a supported socket");
        }
        ((OpenSSLSocketImpl) socket).setUseSessionTickets(useSessionTickets);
    }

    public static byte[] exportKeyingMaterial(SSLSocket socket, String label, byte[] context,
            int length) throws SSLException {
        throw new SSLException("exportKeyingMaterial is not bridged");
    }
}
