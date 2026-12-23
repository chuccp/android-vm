package android.net;

import java.io.IOException;
import java.net.InetAddress;
import java.net.Socket;
import java.net.UnknownHostException;

import javax.net.ssl.KeyManager;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;

import org.nestvm.runtime.BridgedTlsSupport;

/**
 * Guest 侧 AOSP android.net.SSLCertificateSocketFactory 语义实现。
 *
 * <p>平台网络栈（OkHttp / HttpsURLConnection / 第三方网络库）通过
 * {@code getDefault(0)} 获取该工厂，随后用
 * {@code createSocket(InetAddress, port) + setHostname(socket, host)} 建立
 * 按 IP 直连、SNI/证书按主机名校验的 TLS 连接。这里把 TLS 握手委托给 VM
 * 宿主 TLS 桥（宿主完成 DNS/SNI/证书链/主机名校验，不跳过校验）；
 * {@code createSocket(InetAddress, port)} 返回延迟连接 socket，setHostname
 * 更新用于 SNI/证书校验的真实主机名，首次 startHandshake/IO 时建立连接。
 *
 * <p>能力边界：getInsecure 无法关闭宿主链路证书校验（保持安全默认），
 * NPN 扩展仅保留 API 面（TLS 握手由宿主完成）。
 */
public class SSLCertificateSocketFactory extends SSLSocketFactory {

    private final int handshakeTimeoutMillis;
    private final boolean insecure;
    private final SSLSocketFactory bridged = BridgedTlsSupport.newSocketFactory();

    public SSLCertificateSocketFactory() {
        this(0);
    }

    public SSLCertificateSocketFactory(int handshakeTimeoutMillis) {
        this(handshakeTimeoutMillis, null, false);
    }

    SSLCertificateSocketFactory(int handshakeTimeoutMillis, SSLSessionCache cache) {
        this(handshakeTimeoutMillis, cache, false);
    }

    private SSLCertificateSocketFactory(int handshakeTimeoutMillis,
            SSLSessionCache cache, boolean insecure) {
        this.handshakeTimeoutMillis = handshakeTimeoutMillis;
        this.insecure = insecure;
    }

    public static javax.net.SocketFactory getDefault(int timeout) {
        return new SSLCertificateSocketFactory(timeout);
    }

    public static SSLSocketFactory getDefault(int timeout, SSLSessionCache cache) {
        return new SSLCertificateSocketFactory(timeout, cache);
    }

    /**
     * AOSP @SystemApi：给 Apache HttpClient 用的 SSLSocketFactory 适配。
     * 编译期 android.jar 的 apache 类缺少隐藏构造器，运行时 runtime-lib
     * 提供 (javax.net.ssl.SSLSocketFactory) 构造器，用反射桥接。
     */
    public static org.apache.http.conn.ssl.SSLSocketFactory getHttpSocketFactory(
            int timeout, SSLSessionCache cache) {
        try {
            java.lang.reflect.Constructor<?> ctor =
                    org.apache.http.conn.ssl.SSLSocketFactory.class
                            .getDeclaredConstructor(javax.net.ssl.SSLSocketFactory.class);
            ctor.setAccessible(true);
            return (org.apache.http.conn.ssl.SSLSocketFactory) ctor.newInstance(
                    new SSLCertificateSocketFactory(timeout, cache));
        } catch (Throwable t) {
            throw new RuntimeException("getHttpSocketFactory", t);
        }
    }

    public static SSLSocketFactory getInsecure(int timeout, SSLSessionCache cache) {
        return new SSLCertificateSocketFactory(timeout, cache, true);
    }

    /** 宿主 TLS 栈始终使用系统信任锚；setTrustManagers 仅保留 AOSP 方法面。 */
    public void setTrustManagers(TrustManager[] trustManagers) {
    }

    public void setKeyManagers(KeyManager[] keyManagers) {
    }

    public void setNpnProtocols(byte[][] npnProtocols) {
    }

    public byte[] getNpnSelectedProtocol(Socket socket) {
        return null;
    }

    public void setUseSessionTickets(Socket socket, boolean useSessionTickets) {
    }

    /**
     * AOSP 语义：为尚未握手的 socket 设置真实主机名，用于 TLS SNI 与证书
     * 主机名校验。已握手 socket 的 SNI 不可再变更，忽略。
     */
    public void setHostname(Socket socket, String hostname) {
        if (socket == null) throw new IllegalArgumentException("socket == null");
        if (socket instanceof SSLSocket) {
            BridgedTlsSupport.setDeferredHostname(socket, hostname);
        }
    }

    @Override
    public Socket createSocket(Socket socket, String host, int port, boolean autoClose)
            throws IOException {
        if (socket == null) throw new IllegalArgumentException("socket == null");
        return bridged.createSocket(socket, host, port, autoClose);
    }

    @Override
    public Socket createSocket() throws IOException {
        return bridged.createSocket();
    }

    @Override
    public Socket createSocket(InetAddress address, int port, InetAddress localAddress,
            int localPort) throws IOException {
        return createSocket(address, port);
    }

    @Override
    public Socket createSocket(InetAddress address, int port) throws IOException {
        if (address == null) throw new IllegalArgumentException("address == null");
        return BridgedTlsSupport.createDeferredSocket(address, port,
                handshakeTimeoutMillis > 0 ? handshakeTimeoutMillis : 15000);
    }

    @Override
    public Socket createSocket(String host, int port, InetAddress localHost, int localPort)
            throws IOException, UnknownHostException {
        return bridged.createSocket(host, port, localHost, localPort);
    }

    @Override
    public Socket createSocket(String host, int port)
            throws IOException, UnknownHostException {
        return bridged.createSocket(host, port);
    }

    @Override
    public String[] getDefaultCipherSuites() {
        return bridged.getDefaultCipherSuites();
    }

    @Override
    public String[] getSupportedCipherSuites() {
        return bridged.getSupportedCipherSuites();
    }
}
