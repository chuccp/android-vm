package javax.net.ssl;

import java.io.IOException;
import java.net.InetAddress;
import java.net.Socket;
import java.net.UnknownHostException;
import com.android.org.conscrypt.SSLParametersImpl;

/**
 * 桥接 SSLSocketFactory：每次 createSocket 向宿主 TLS 栈建立一条独立 TLS
 * 连接（不使用 guest 明文 socket fd；DNS/SNI/证书链/主机名校验由宿主完成）。
 */
public class BridgedSSLSocketFactory extends SSLSocketFactory {
    // OkHttp AndroidPlatform 从 SSLSocketFactory 的 sslParameters 字段提取信任管理器。
    private final SSLParametersImpl sslParameters =
            new SSLParametersImpl(new BridgedX509TrustManager());

    public BridgedSSLSocketFactory() {
    }

    @Override
    public Socket createSocket() {
        return new BridgedSSLSocket();
    }

    @Override
    public Socket createSocket(String host, int port)
            throws IOException, UnknownHostException {
        BridgedSSLSocket socket = new BridgedSSLSocket();
        socket.connectTls(host, port, 0);
        return socket;
    }

    @Override
    public Socket createSocket(String host, int port, InetAddress localHost, int localPort)
            throws IOException, UnknownHostException {
        // 本地绑定面不透传（宿主 TLS 栈代连）；目标语义保持一致。
        return createSocket(host, port);
    }

    @Override
    public Socket createSocket(InetAddress host, int port) throws IOException {
        return createSocket(addressName(host), port);
    }

    @Override
    public Socket createSocket(InetAddress address, int port, InetAddress localAddress,
                               int localPort) throws IOException {
        return createSocket(addressName(address), port);
    }

    @Override
    public Socket createSocket(Socket s, String host, int port, boolean autoClose)
            throws IOException {
        BridgedSSLSocket socket = new BridgedSSLSocket();
        // 原始 guest 明文连接不承载 TLS 字节流（宿主对目标 host:port 新建
        // TLS），但必须保持打开：OkHttp RealConnection.isHealthy() 读取
        // rawSocket.isClosed 判定健康度。autoClose 语义延后到 SSLSocket.close()。
        // 延迟到 startHandshake/IO 再 OPEN，让 configureTlsExtensions 写入的
        // ALPN 协议列表参与真实握手。
        socket.prepareDeferredConnect(host, port, 0, s, autoClose);
        return socket;
    }

    /**
     * 创建一个延迟建立 TLS 的 SSLSocket（AOSP SSLCertificateSocketFactory
     * createSocket(InetAddress, port) 语义）：调用方随后可用 setHostname
     * 指定真实主机名，首次 startHandshake/IO 时才由宿主 TLS 桥连接。
     */
    public static Socket createDeferredSocket(InetAddress address, int port, int timeoutMs) {
        BridgedSSLSocket socket = new BridgedSSLSocket();
        socket.prepareDeferredConnect(address, port, timeoutMs);
        return socket;
    }

    /** 为延迟连接的桥接 SSLSocket 设置 SNI/主机名校验主机名。 */
    public static void setDeferredHostname(Socket socket, String hostname) {
        if (socket instanceof BridgedSSLSocket) {
            ((BridgedSSLSocket) socket).setDeferredHostname(hostname);
        }
    }

    @Override
    public String[] getDefaultCipherSuites() {
        return BridgedSSLSocket.defaultCipherSuites();
    }

    @Override
    public String[] getSupportedCipherSuites() {
        return BridgedSSLSocket.defaultCipherSuites();
    }

    private static String addressName(InetAddress address) {
        if (address == null) return null;
        // 不走反向 DNS（guest 网络栈阻塞面）：地址字面量作为 SNI 目标；
        // OkHttp 主路径经 createSocket(String,...) 提供真实主机名。
        return address.getHostAddress();
    }

    private static void closeQuietly(Socket socket) {
        if (socket == null) return;
        try {
            socket.close();
        } catch (Throwable ignored) {
        }
    }
}
