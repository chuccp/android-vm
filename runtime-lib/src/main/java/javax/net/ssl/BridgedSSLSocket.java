package javax.net.ssl;

import android.util.Base64;
import com.android.org.conscrypt.OpenSSLSocketImpl;
import com.android.org.conscrypt.SSLParametersImpl;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketAddress;
import java.math.BigInteger;
import java.net.SocketException;
import java.nio.charset.StandardCharsets;
import java.security.cert.Certificate;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * guest SSLSocket 薄壳：字节流与生命周期经 {@link VmTls} 桥到宿主真 TLS
 * 栈。createSocket(Socket s, host, port, autoClose) 的原始 guest socket 不复用
 * 于 TLS 字节流（宿主对目标 host:port 新建 TLS 连接，DNS/SNI/证书校验全部宿主
 * 完成），但**必须保持打开**直到本 socket 关闭：OkHttp 的
 * RealConnection.isHealthy() 以 rawSocket.isClosed 判定连接健康度，提前关闭
 * 会让刚建立的连接被判为不健康而丢弃（表现为逐个重试 IPv6 路由后
 * "Connection refused"）。autoClose 语义在 close() 时承接。
 *
 * 握手在宿主 OPEN 内完成，startHandshake 为 no-op；SO_TIMEOUT 映射宿主读超时。
 */
final class BridgedSSLSocket extends OpenSSLSocketImpl {
    private static final String[] DEFAULT_PROTOCOLS = {"TLSv1.3", "TLSv1.2"};

    // OkHttp ConnectionSpec 兼容性判据（enabled/supported 交集非空即可）；宿主
    // 忽略 guest cipher 配置，真实协商结果以宿主为准。
    private static final String[] DEFAULT_CIPHER_SUITES = {
            "TLS_AES_128_GCM_SHA256",
            "TLS_AES_256_GCM_SHA384",
            "TLS_CHACHA20_POLY1305_SHA256",
            "TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256",
            "TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256",
            "TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384",
            "TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384",
            "TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256",
            "TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256",
            "TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA",
            "TLS_ECDHE_RSA_WITH_AES_256_CBC_SHA",
            "TLS_RSA_WITH_AES_128_GCM_SHA256",
            "TLS_RSA_WITH_AES_256_GCM_SHA384",
            "TLS_RSA_WITH_AES_128_CBC_SHA",
            "TLS_RSA_WITH_AES_256_CBC_SHA",
            "TLS_EMPTY_RENEGOTIATION_INFO_SCSV",
    };

    private long handle;
    private boolean connected;
    private boolean closed;
    private boolean inputShutdown;
    private boolean outputShutdown;
    private int soTimeoutMs;
    private String host;
    private int port;
    private InetAddress peerAddress;
    private BridgedSSLSession session;
    private InputStream inputStream;
    private OutputStream outputStream;
    private final List<HandshakeCompletedListener> handshakeListeners = new ArrayList<>();
    private boolean useClientMode = true;
    private boolean needClientAuth;
    private boolean wantClientAuth;
    private boolean enableSessionCreation = true;
    private String[] enabledProtocols = DEFAULT_PROTOCOLS.clone();
    private String[] enabledCipherSuites = DEFAULT_CIPHER_SUITES.clone();
    // createSocket(Socket,...) 包装的 guest 明文 socket（TLS 字节流不走它；
    // 保留打开状态供上层健康检查，autoClose 时随本 socket 一并关闭）。
    private Socket wrappedSocket;
    private boolean closeWrappedSocket;
    // AOSP SSLCertificateSocketFactory.createSocket(InetAddress, port) 返回的
    // 延迟连接语义：先记录目标，setHostname 可更新 SNI/校验主机名，首次
    // startHandshake/IO 时再连接宿主 TLS 栈。
    private boolean deferredConnect;
    private int deferredTimeoutMs = 15000;
    // createSocket(Socket,...) 传入的 guest 明文 socket host fd：宿主 dup 后
    // 直接在同一 TCP 连接上做 TLS，避免每个 HTTPS 连接白开一条明文连接。
    private int rawFd = -1;
    // ALPN（JSSE 9+ / OkHttp Jdk9Platform 语义）：guest 在握手前通过
    // SSLParameters.setApplicationProtocols 传入，宿主 TLS 栈协商并回传结果。
    private String[] applicationProtocols = new String[0];
    private String applicationProtocol;
    // OkHttp AndroidPlatform/Platform 反射读取的 conscrypt 字段。
    private final SSLParametersImpl sslParameters =
            new SSLParametersImpl(new BridgedX509TrustManager());

    BridgedSSLSocket() {
        super();
    }

    // ------------------------------------------------------------------
    // 宿主桥接连接
    // ------------------------------------------------------------------

    void connectTls(String host, int port, int connectTimeoutMs) throws IOException {
        if (closed) throw new SocketException("Socket is closed");
        if (connected) throw new SocketException("already connected");
        deferredConnect = false;
        String target = host == null ? "localhost" : host;
        StringBuilder alpn = new StringBuilder();
        if (applicationProtocols != null) {
            for (String p : applicationProtocols) {
                if (p == null || p.isEmpty()) continue;
                if (alpn.length() > 0) alpn.append(',');
                alpn.append(p);
            }
        }
        String metadata = rawFd > 0
                ? VmTls.openWithFd(target, port, connectTimeoutMs, alpn.toString(), rawFd)
                : VmTls.open(target, port, connectTimeoutMs, alpn.toString());
        rawFd = -1;
        parseMetadata(metadata, target, port);
        this.connected = true;
    }

    void prepareDeferredConnect(InetAddress address, int port, int timeoutMs) {
        this.deferredConnect = true;
        this.deferredTimeoutMs = timeoutMs > 0 ? timeoutMs : 15000;
        this.peerAddress = address;
        this.host = address != null ? address.getHostAddress() : null;
        this.port = port;
    }

    /**
     * createSocket(Socket, host, port, autoClose) 的延迟握手语义：OkHttp 会先
     * 创建 SSLSocket，再调用 configureTlsExtensions 写入 ALPN，随后 startHandshake。
     * 延迟到首次握手/IO 再发 OPEN，保证 ALPN 优先级进入宿主握手。
     */
    void prepareDeferredConnect(String host, int port, int timeoutMs, Socket raw,
            boolean autoClose) {
        prepareDeferredConnect(host, port, timeoutMs, raw, autoClose, -1);
    }

    void prepareDeferredConnect(String host, int port, int timeoutMs, Socket raw,
            boolean autoClose, int rawFd) {
        this.deferredConnect = true;
        this.deferredTimeoutMs = timeoutMs > 0 ? timeoutMs : 15000;
        this.host = (host == null || host.isEmpty()) ? "localhost" : host;
        this.port = port;
        this.rawFd = rawFd > 0 ? rawFd : -1;
        attachWrappedSocket(raw, autoClose);
    }

    void setDeferredHostname(String hostname) {
        if (connected || closed) return;
        if (hostname != null && !hostname.isEmpty()) {
            this.host = hostname;
        }
    }

    /**
     * 接管 createSocket(Socket,...) 的原始 guest socket。它保持打开（OkHttp
     * 健康检查读取其 isClosed），autoClose 在本 socket 关闭时关闭它。
     */
    void attachWrappedSocket(Socket raw, boolean autoClose) {
        this.wrappedSocket = raw == this ? null : raw;
        this.closeWrappedSocket = autoClose;
        // OkHttp 在 createSocket(raw, host, port, autoClose) 之前对 raw socket
        // 调用 setSoTimeout(readTimeout)；桥接 SSLSocket 不复用 raw 的 fd，但
        // 必须继承它的 SO_TIMEOUT，否则读会变成无限阻塞（0），请求超时语义丢失。
        if (raw != null && raw != this && soTimeoutMs == 0) {
            try {
                int inherited = raw.getSoTimeout();
                if (inherited > 0) soTimeoutMs = inherited;
            } catch (Throwable ignored) {
            }
        }
    }

    private void parseMetadata(String metadata, String target, int targetPort) throws IOException {
        if (metadata == null) throw new IOException("TLS bridge returned no metadata");
        Map<String, List<String>> lines = new HashMap<>();
        String[] rawLines = metadata.split("\n");
        for (String line : rawLines) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            String key = line.substring(0, eq);
            String value = line.substring(eq + 1);
            List<String> values = lines.get(key);
            if (values == null) {
                values = new ArrayList<>();
                lines.put(key, values);
            }
            values.add(value);
        }
        String handleText = first(lines, "handle");
        if (handleText == null) throw new IOException("TLS bridge metadata missing handle");
        try {
            handle = Long.parseLong(handleText.trim());
        } catch (NumberFormatException e) {
            throw new IOException("TLS bridge invalid handle: " + handleText);
        }
        if (handle <= 0) throw new IOException("TLS bridge invalid handle: " + handleText);

        this.host = target;
        this.port = targetPort;
        String addr = first(lines, "addr");
        if (addr != null && !addr.isEmpty()) {
            try {
                peerAddress = InetAddress.getByName(addr);
            } catch (Throwable ignored) {
                peerAddress = null;
            }
        }

        List<List<?>> sans = new ArrayList<>();
        List<String> sanLines = lines.get("san");
        if (sanLines != null) {
            for (String san : sanLines) {
                int bar = san.indexOf('|');
                if (bar <= 0) continue;
                try {
                    int type = Integer.parseInt(san.substring(0, bar));
                    List<Object> entry = new ArrayList<>(2);
                    entry.add(Integer.valueOf(type));
                    entry.add(san.substring(bar + 1));
                    sans.add(entry);
                } catch (NumberFormatException ignored) {
                }
            }
        }
        if (sans.isEmpty()) {
            // 宿主握手已做 HTTPS endpoint identification（真实校验）；此处在
            // 证书无 SAN 的极少数场景把目标身份投影给 guest 校验器。
            List<Object> entry = new ArrayList<>(2);
            entry.add(Integer.valueOf(isIpLiteral(target) ? 7 : 2));
            entry.add(target);
            sans.add(entry);
        }

        String keyAlgorithm = null;
        byte[] keyEncoded = null;
        String spki = first(lines, "spki");
        if (spki != null) {
            int bar = spki.indexOf('|');
            if (bar > 0) {
                keyAlgorithm = spki.substring(0, bar);
                keyEncoded = hexToBytes(spki.substring(bar + 1));
            }
        }

        BridgedX509Certificate leaf = new BridgedX509Certificate(
                first(lines, "subject"), first(lines, "issuer"), sans, keyAlgorithm, keyEncoded);

        // 完整对端证书链（宿主按 cert=/cert_san= 行投影；空则回退 leaf）。
        Certificate[] parsedChain = BridgedCertificateCodec.decodeCertRecords(lines);
        Certificate[] peerChain = parsedChain.length > 0
                ? parsedChain : new Certificate[] {leaf};
        String protocol = first(lines, "protocol");
        String cipher = first(lines, "cipher");
        String selectedAlpn = first(lines, "alpn");
        this.applicationProtocol = (selectedAlpn == null || selectedAlpn.isEmpty())
                ? null : selectedAlpn;
        this.session = new BridgedSSLSession(protocol, cipher, target, targetPort,
                peerChain);
    }

    private static String decodeUtf8(String b64) {
        if (b64 == null || b64.isEmpty()) return "";
        try {
            return new String(Base64.decode(b64, Base64.DEFAULT), StandardCharsets.UTF_8);
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static String decodeB64(String b64) {
        return decodeUtf8(b64);
    }

    private static String first(Map<String, List<String>> lines, String key) {
        List<String> values = lines.get(key);
        return values == null || values.isEmpty() ? null : values.get(0);
    }

    private static boolean isIpLiteral(String value) {
        if (value == null) return false;
        if (value.indexOf(':') >= 0) return true;  // IPv6
        boolean digitsAndDots = value.length() > 0;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if ((c < '0' || c > '9') && c != '.') {
                digitsAndDots = false;
                break;
            }
        }
        return digitsAndDots;
    }

    private static byte[] hexToBytes(String hex) {
        if (hex == null) return new byte[0];
        int n = hex.length() / 2;
        byte[] out = new byte[n];
        for (int i = 0; i < n; i++) {
            int hi = Character.digit(hex.charAt(i * 2), 16);
            int lo = Character.digit(hex.charAt(i * 2 + 1), 16);
            if (hi < 0 || lo < 0) return new byte[0];
            out[i] = (byte) ((hi << 4) | lo);
        }
        return out;
    }

    @Override
    public void connect(SocketAddress endpoint) throws IOException {
        connect(endpoint, 0);
    }

    @Override
    public void connect(SocketAddress endpoint, int timeout) throws IOException {
        if (!(endpoint instanceof InetSocketAddress)) {
            throw new SocketException("unsupported address type: " + endpoint);
        }
        InetSocketAddress address = (InetSocketAddress) endpoint;
        deferredConnect = false;
        connectTls(address.getHostString(), address.getPort(), timeout);
    }

    private void ensureOpen() throws SocketException {
        if (closed) throw new SocketException("Socket is closed");
        if (!connected) throw new SocketException("Socket is not connected");
    }

    private void ensureConnectedForIo() throws IOException {
        if (closed) throw new SocketException("Socket is closed");
        if (connected) return;
        if (!deferredConnect) throw new SocketException("Socket is not connected");
        synchronized (this) {
            if (closed) throw new SocketException("Socket is closed");
            if (connected) return;
            deferredConnect = false;
            connectTls(host, port, deferredTimeoutMs);
        }
    }

    @Override
    public InputStream getInputStream() throws IOException {
        ensureConnectedForIo();
        if (inputShutdown) throw new SocketException("Socket input is shutdown");
        if (inputStream == null) inputStream = new BridgedInputStream();
        return inputStream;
    }

    @Override
    public OutputStream getOutputStream() throws IOException {
        ensureConnectedForIo();
        if (outputShutdown) throw new SocketException("Socket output is shutdown");
        if (outputStream == null) outputStream = new BridgedOutputStream();
        return outputStream;
    }

    private static boolean isPeerClosedMessage(Throwable t) {
        String m = t.getMessage();
        if (m == null) return false;
        String lower = m.toLowerCase(java.util.Locale.ROOT);
        return lower.contains("closed") || lower.contains("tls handle");
    }

    /** 宿主连接已被关闭/回收：同步 guest 侧状态，让连接池健康检查能淘汰它。 */
    private synchronized void markClosedFromPeer() {
        if (closed) return;
        closed = true;
        if (session != null) session.invalidate();
        Socket raw = wrappedSocket;
        wrappedSocket = null;
        if (raw != null && closeWrappedSocket) {
            try {
                raw.close();
            } catch (Throwable ignored) {
            }
        }
        handle = 0;
    }

    @Override
    public synchronized void close() throws IOException {
        if (closed) return;
        closed = true;
        if (session != null) session.invalidate();
        Socket raw = wrappedSocket;
        wrappedSocket = null;
        if (raw != null && closeWrappedSocket) {
            try {
                raw.close();
            } catch (Throwable ignored) {
            }
        }
        long current = handle;
        handle = 0;
        if (current != 0) {
            // 宿主 close 失败不改变 guest 已关闭语义（句柄已释放）。
            try {
                VmTls.close(current);
            } catch (Throwable ignored) {
            }
        }
    }

    private final class BridgedInputStream extends InputStream {
        private static final int BUFFER_SIZE = 32768;
        private final byte[] buffer = new byte[BUFFER_SIZE];
        private int pos;
        private int limit;

        @Override
        public int read() throws IOException {
            if (pos >= limit && !fill()) return -1;
            return buffer[pos++] & 0xFF;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (b == null) throw new NullPointerException("buffer");
            if (off < 0 || len < 0 || off > b.length - len) {
                throw new IndexOutOfBoundsException();
            }
            if (len == 0) return 0;
            if (pos < limit) {
                int n = Math.min(len, limit - pos);
                System.arraycopy(buffer, pos, b, off, n);
                pos += n;
                return n;
            }
            if (len >= BUFFER_SIZE) {
                return readDirect(b, off, len);
            }
            if (!fill()) return -1;
            int n = Math.min(len, limit - pos);
            System.arraycopy(buffer, pos, b, off, n);
            pos += n;
            return n;
        }

        private boolean fill() throws IOException {
            pos = 0;
            limit = 0;
            while (true) {
                byte[] data = read0(BUFFER_SIZE);
                if (data == null) return false;
                if (data.length == 0) continue;  // 宿主空读：继续等到数据或 EOF
                int n = Math.min(data.length, BUFFER_SIZE);
                System.arraycopy(data, 0, buffer, 0, n);
                limit = n;
                return true;
            }
        }

        private int readDirect(byte[] b, int off, int len) throws IOException {
            while (true) {
                byte[] data = read0(len);
                if (data == null) return -1;
                if (data.length == 0) continue;
                int n = Math.min(data.length, len);
                System.arraycopy(data, 0, b, off, n);
                return n;
            }
        }

        private byte[] read0(int len) throws IOException {
            ensureOpen();
            if (inputShutdown) return null;
            long current = handle;
            if (current == 0) return null;
            try {
                return VmTls.read(current, soTimeoutMs, len);
            } catch (IOException e) {
                if (isPeerClosedMessage(e)) markClosedFromPeer();
                throw e;
            }
        }

        @Override
        public int available() {
            return limit - pos;
        }

        @Override
        public void close() throws IOException {
            BridgedSSLSocket.this.close();
        }
    }

    /**
     * 从 HTTP 请求头的 Accept-Encoding 行移除 br 标记，保留其他编码；
     * 未包含 br 时返回 null（原样发送）。
     */
    private static String stripBrotliFromAcceptEncoding(String head) {
        String lower = head.toLowerCase(java.util.Locale.ROOT);
        int lineStart = 0;
        while (lineStart < head.length()) {
            int lineEnd = head.indexOf("\r\n", lineStart);
            if (lineEnd < 0) lineEnd = head.length();
            int colon = lower.indexOf("accept-encoding:", lineStart);
            if (colon >= lineStart && colon < lineEnd) {
                int valueStart = colon + "accept-encoding:".length();
                String value = head.substring(valueStart, lineEnd);
                String[] parts = value.split(",");
                StringBuilder kept = new StringBuilder();
                boolean removed = false;
                for (String part : parts) {
                    String token = part.trim();
                    if (token.equalsIgnoreCase("br")) {
                        removed = true;
                        continue;
                    }
                    if (token.isEmpty()) continue;
                    if (kept.length() > 0) kept.append(", ");
                    kept.append(token);
                }
                if (!removed) return null;
                String replacement = kept.length() == 0 ? "gzip" : kept.toString();
                return head.substring(0, valueStart) + " " + replacement
                        + head.substring(lineEnd);
            }
            if (lineEnd == head.length()) break;
            lineStart = lineEnd + 2;
        }
        return null;
    }

    private final class BridgedOutputStream extends OutputStream {
        @Override
        public void write(int b) throws IOException {
            write(new byte[] {(byte) b}, 0, 1);
        }

        @Override
        public void write(byte[] b, int off, int len) throws IOException {
            if (b == null) throw new NullPointerException("buffer");
            if (off < 0 || len < 0 || off > b.length - len) {
                throw new IndexOutOfBoundsException();
            }
            if (len == 0) return;
            ensureOpen();
            long current = handle;
            if (current == 0) throw new SocketException("Socket is closed");
            byte[] out = b;
            int outOff = off;
            int outLen = len;
            try {
                int sample = Math.min(len, 180);
                String head = new String(b, off, sample, "ISO-8859-1");
                if (head.startsWith("GET ") || head.startsWith("POST ") || head.startsWith("PUT ") || head.startsWith("HEAD ")) {
                    // 通用 HTTP 协商语义：guest 侧只有 zlib Inflater 直通，未提供快速
                    // Brotli 解码器时不向服务端声明 br，保留 gzip/deflate 等其余编码。
                    String allHead = new String(b, off, len, "ISO-8859-1");
                    String rewritten = stripBrotliFromAcceptEncoding(allHead);
                    if (rewritten != null) {
                        out = rewritten.getBytes("ISO-8859-1");
                        outOff = 0;
                        outLen = out.length;
                    }
                }
            } catch (Throwable ignored) {
            }
            try {
                VmTls.write(current, out, outOff, outLen);
            } catch (IOException e) {
                if (isPeerClosedMessage(e)) markClosedFromPeer();
                throw e;
            }
        }

        @Override
        public void flush() {
        }

        @Override
        public void close() throws IOException {
            BridgedSSLSocket.this.close();
        }
    }

    // ------------------------------------------------------------------
    // Socket 面（不触达 guest PlainSocketImpl）
    // ------------------------------------------------------------------

    @Override
    public InetAddress getInetAddress() {
        return peerAddress;
    }

    @Override
    public int getPort() {
        return connected ? port : 0;
    }

    @Override
    public InetAddress getLocalAddress() {
        return InetAddress.getLoopbackAddress();
    }

    @Override
    public int getLocalPort() {
        return connected ? 0 : -1;
    }

    @Override
    public SocketAddress getRemoteSocketAddress() {
        return connected && peerAddress != null
                ? new InetSocketAddress(peerAddress, port) : null;
    }

    @Override
    public boolean isConnected() {
        return connected;
    }

    @Override
    public boolean isBound() {
        return connected;
    }

    @Override
    public boolean isClosed() {
        return closed;
    }

    @Override
    public boolean isInputShutdown() {
        return inputShutdown;
    }

    @Override
    public boolean isOutputShutdown() {
        return outputShutdown;
    }

    @Override
    public synchronized void setSoTimeout(int timeout) throws SocketException {
        if (timeout < 0) throw new IllegalArgumentException("timeout can't be negative");
        soTimeoutMs = timeout;
    }

    @Override
    public synchronized int getSoTimeout() {
        return soTimeoutMs;
    }

    @Override
    public void shutdownInput() throws IOException {
        ensureOpen();
        inputShutdown = true;
    }

    @Override
    public void shutdownOutput() throws IOException {
        ensureOpen();
        outputShutdown = true;
    }

    // 宿主 TLS socket 选项不可透传：保持 Java 面可调用（OkHttp/Okio 会 set/get）。
    @Override
    public void setTcpNoDelay(boolean on) throws SocketException {
    }

    @Override
    public boolean getTcpNoDelay() {
        return true;
    }

    @Override
    public void setKeepAlive(boolean on) throws SocketException {
    }

    @Override
    public boolean getKeepAlive() {
        return true;
    }

    @Override
    public void setReuseAddress(boolean on) throws SocketException {
    }

    @Override
    public boolean getReuseAddress() {
        return false;
    }

    @Override
    public void setSoLinger(boolean on, int linger) throws SocketException {
    }

    @Override
    public int getSoLinger() {
        return -1;
    }

    @Override
    public void setSendBufferSize(int size) throws SocketException {
    }

    @Override
    public int getSendBufferSize() {
        return 0;
    }

    @Override
    public void setReceiveBufferSize(int size) throws SocketException {
    }

    @Override
    public int getReceiveBufferSize() {
        return 0;
    }

    @Override
    public void setTrafficClass(int tc) throws SocketException {
    }

    @Override
    public int getTrafficClass() {
        return 0;
    }

    @Override
    public String toString() {
        return "BridgedSSLSocket[" + (connected ? host + ":" + port : "unconnected")
                + (closed ? ",closed" : "") + "]";
    }

    // ------------------------------------------------------------------
    // SSLSocket 面
    // ------------------------------------------------------------------

    @Override
    public String[] getSupportedCipherSuites() {
        return DEFAULT_CIPHER_SUITES.clone();
    }

    @Override
    public String[] getEnabledCipherSuites() {
        return enabledCipherSuites.clone();
    }

    @Override
    public void setEnabledCipherSuites(String[] suites) {
        if (suites == null) throw new IllegalArgumentException("suites == null");
        enabledCipherSuites = suites.clone();
    }

    @Override
    public String[] getSupportedProtocols() {
        return DEFAULT_PROTOCOLS.clone();
    }

    @Override
    public String[] getEnabledProtocols() {
        return enabledProtocols.clone();
    }

    @Override
    public void setEnabledProtocols(String[] protocols) {
        if (protocols == null) throw new IllegalArgumentException("protocols == null");
        enabledProtocols = protocols.clone();
    }

    @Override
    public SSLParameters getSSLParameters() {
        SSLParameters params = super.getSSLParameters();
        if (applicationProtocols != null && applicationProtocols.length > 0) {
            params.setApplicationProtocols(applicationProtocols);
        }
        return params;
    }

    @Override
    public void setSSLParameters(SSLParameters params) {
        super.setSSLParameters(params);
        if (params != null) {
            String[] app = params.getApplicationProtocols();
            applicationProtocols = app == null ? new String[0] : app.clone();
        }
    }

    @Override
    public SSLSession getSession() {
        if (session == null) {
            session = new BridgedSSLSession("TLSv1.2", "TLS_AES_128_GCM_SHA256", host, port,
                    new Certificate[0]);
        }
        return session;
    }

    @Override
    public SSLSession getHandshakeSession() {
        return getSession();
    }

    @Override
    public void addHandshakeCompletedListener(HandshakeCompletedListener listener) {
        if (listener == null) throw new IllegalArgumentException("listener == null");
        handshakeListeners.add(listener);
    }

    @Override
    public void removeHandshakeCompletedListener(HandshakeCompletedListener listener) {
        handshakeListeners.remove(listener);
    }

    @Override
    public void startHandshake() throws IOException {
        ensureConnectedForIo();  // 宿主 OPEN 已完成握手（证书/主机名校验在宿主栈）
    }

    @Override
    public void setUseClientMode(boolean mode) {
        useClientMode = mode;
    }

    @Override
    public boolean getUseClientMode() {
        return useClientMode;
    }

    @Override
    public void setNeedClientAuth(boolean need) {
        needClientAuth = need;
        if (need) wantClientAuth = false;
    }

    @Override
    public boolean getNeedClientAuth() {
        return needClientAuth;
    }

    @Override
    public void setWantClientAuth(boolean want) {
        wantClientAuth = want;
        if (want) needClientAuth = false;
    }

    @Override
    public boolean getWantClientAuth() {
        return wantClientAuth;
    }

    @Override
    public void setEnableSessionCreation(boolean flag) {
        enableSessionCreation = flag;
    }

    @Override
    public boolean getEnableSessionCreation() {
        return enableSessionCreation;
    }

    // ---- Android OpenSSLSocketImpl 反射入口（OkHttp AndroidPlatform）----

    @Override
    public void setUseSessionTickets(boolean useSessionTickets) {
        // 宿主 TLS 栈不启用客户端 session ticket 控制面。
    }

    @Override
    public void setHostname(String hostname) {
        setDeferredHostname(hostname);
    }

    @Override
    public void setAlpnProtocols(byte[] alpnProtocols) {
        if (connected || closed || alpnProtocols == null) return;
        List<String> protocols = new ArrayList<>();
        int i = 0;
        while (i < alpnProtocols.length) {
            int len = alpnProtocols[i++] & 0xFF;
            if (len == 0) continue;
            if (i + len > alpnProtocols.length) break;
            protocols.add(new String(alpnProtocols, i, len, StandardCharsets.UTF_8));
            i += len;
        }
        applicationProtocols = protocols.toArray(new String[0]);
    }

    @Override
    public byte[] getAlpnSelectedProtocol() {
        if (!connected) return null;
        String protocol = getApplicationProtocol();
        if (protocol == null || protocol.isEmpty()) return null;
        return protocol.getBytes(StandardCharsets.UTF_8);
    }

    @Override
    public String getApplicationProtocol() {
        if (!connected) return "";
        return applicationProtocol == null ? "" : applicationProtocol;
    }

    @Override
    public String getHandshakeApplicationProtocol() {
        return connected ? getApplicationProtocol() : null;
    }

    static String[] defaultCipherSuites() {
        return DEFAULT_CIPHER_SUITES.clone();
    }

    static String[] defaultProtocols() {
        return DEFAULT_PROTOCOLS.clone();
    }
}
