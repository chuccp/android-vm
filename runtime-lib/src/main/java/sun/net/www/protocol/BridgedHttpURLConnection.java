package sun.net.www.protocol;

import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.security.Principal;
import java.security.cert.Certificate;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Deque;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLPeerUnverifiedException;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/**
 * VM 侧 HttpURLConnection/HttpsURLConnection 实现（lib 优先面）：
 * runtime.dex 未随包 sun.net.www.protocol.{http,https}.Handler（JDK 的
 * URL 协议实现依赖 HttpClient/KeepAliveCache 全套），URL.openConnection()
 * 因此抛 "unknown protocol: https"，zcloud/FileDownloader 等 URLConnection
 * 下载链全部失效（RN bundle 同步超时的根因）。
 *
 * 本类用 guest 自己的 Socket / BridgedSSLSocket（宿主 TLS 桥）实现最小
 * HTTP/1.1 客户端面：请求头透传、状态行/响应头解析、chunked 与
 * Content-Length 响应体、3xx 跟随（限 5 跳）、超时映射。
 */
public class BridgedHttpURLConnection extends HttpsURLConnection {

    private final String scheme;
    private final Map<String, List<String>> requestHeaders = new LinkedHashMap<>();
    private String requestMethod;
    private boolean followRedirects = true;

    private Socket socket;
    private InputStream socketIn;
    private OutputStream socketOut;
    private OutputStream requestOut;
    private boolean chunkedRequest;
    private boolean deferredRequest;
    private String pendingHead;
    private boolean requestFinished;
    private boolean responseParsed;
    private int responseCode = -1;
    private String responseMessage = "";
    private final Map<String, List<String>> responseHeaders = new LinkedHashMap<>();
    private InputStream bodyStream;

    // HTTP/1.1 持久连接（keep-alive）复用。宿主真机/OkHttp 默认按主机复用
    // TLS/TCP 连接；VM 早先每个请求强制 Connection: close，导致每个 API/瓦片
    // 都重新建 TCP+TLS（高德等应用表现为请求慢、并发连接堆积、地图资源加载
    // 不完整）。这里使用通用空闲连接池：响应体完整读完后归还，下一次同
    // scheme/host/port/SNI 请求优先复用，失败时自动回退到新建连接。
    private boolean responseReusable;
    private boolean releasedToPool;
    private boolean socketReused;
    private boolean retriedFresh;
    private boolean requestClose;
    private boolean skipPoolOnce;
    private boolean httpsConnection;
    private String poolKey;

    private static final class IdleConnection {
        final Socket socket;
        final InputStream in;
        final OutputStream out;
        final long idleSinceNanos;
        final boolean https;

        IdleConnection(Socket socket, InputStream in, OutputStream out, boolean https) {
            this.socket = socket;
            this.in = in;
            this.out = out;
            this.https = https;
            this.idleSinceNanos = System.nanoTime();
        }
    }

    private static final class ConnectionPool {
        static final int MAX_IDLE_PER_HOST = 5;
        static final int MAX_IDLE_TOTAL = 24;
        // 目标对齐常见客户端 keep-alive 窗口；宿主 TLS 桥空闲回收阈值更长
        // （360 秒），这里取 180 秒，限制 24 条空闲连接控制内存。
        static final long MAX_IDLE_NANOS = 180L * 1000L * 1000L * 1000L;

        private static final Map<String, Deque<IdleConnection>> IDLE = new HashMap<>();
        private static int total;

        static synchronized IdleConnection acquire(String key) {
            pruneLocked();
            Deque<IdleConnection> q = IDLE.get(key);
            if (q == null) return null;
            while (!q.isEmpty()) {
                IdleConnection c = q.pollLast();
                total--;
                if (isUsable(c)) {
                    if (q.isEmpty()) IDLE.remove(key);
                    return c;
                }
                closeQuietly(c.socket);
            }
            if (q.isEmpty()) IDLE.remove(key);
            return null;
        }

        static synchronized void release(String key, Socket socket, InputStream in,
                                         OutputStream out, boolean https) {
            if (key == null || socket == null) {
                closeQuietly(socket);
                return;
            }
            pruneLocked();
            if (socket.isClosed() || socket.isInputShutdown() || socket.isOutputShutdown()) {
                closeQuietly(socket);
                return;
            }
            Deque<IdleConnection> q = IDLE.get(key);
            if (q == null) {
                q = new ArrayDeque<>();
                IDLE.put(key, q);
            }
            if (q.size() >= MAX_IDLE_PER_HOST) {
                IdleConnection old = q.pollFirst();
                if (old != null) {
                    total--;
                    closeQuietly(old.socket);
                }
            }
            q.addLast(new IdleConnection(socket, in, out, https));
            total++;
            while (total > MAX_IDLE_TOTAL) {
                String victimKey = null;
                IdleConnection victim = null;
                long oldest = Long.MAX_VALUE;
                for (Map.Entry<String, Deque<IdleConnection>> e : IDLE.entrySet()) {
                    IdleConnection head = e.getValue().peekFirst();
                    if (head != null && head.idleSinceNanos < oldest) {
                        oldest = head.idleSinceNanos;
                        victimKey = e.getKey();
                        victim = head;
                    }
                }
                if (victim == null) break;
                Deque<IdleConnection> vq = IDLE.get(victimKey);
                if (vq != null) {
                    vq.pollFirst();
                    if (vq.isEmpty()) IDLE.remove(victimKey);
                }
                total--;
                closeQuietly(victim.socket);
            }
        }

        private static boolean isUsable(IdleConnection c) {
            if (System.nanoTime() - c.idleSinceNanos > MAX_IDLE_NANOS) return false;
            Socket s = c.socket;
            if (!(s instanceof SSLSocket) && c.https) return false;
            if (s.isClosed() || s.isInputShutdown() || s.isOutputShutdown()) return false;
            try {
                // 空闲连接上不应有未读字节；有数据说明对端已发送 FIN/错包或
                // 上一响应未读干净，直接丢弃最安全。
                if (c.in.available() > 0) return false;
            } catch (IOException ignored) {
                return false;
            }
            return true;
        }

        private static void pruneLocked() {
            long now = System.nanoTime();
            java.util.Iterator<Map.Entry<String, Deque<IdleConnection>>> it =
                    IDLE.entrySet().iterator();
            while (it.hasNext()) {
                Map.Entry<String, Deque<IdleConnection>> e = it.next();
                Deque<IdleConnection> q = e.getValue();
                while (!q.isEmpty()) {
                    IdleConnection head = q.peekFirst();
                    if (head == null || now - head.idleSinceNanos > MAX_IDLE_NANOS
                            || head.socket.isClosed()) {
                        IdleConnection old = q.pollFirst();
                        if (old != null) {
                            total--;
                            closeQuietly(old.socket);
                        }
                    } else {
                        break;
                    }
                }
                if (q.isEmpty()) it.remove();
            }
        }
    }

    public BridgedHttpURLConnection(URL url, String scheme) {
        super(url);
        this.scheme = scheme;
    }

    // ---- 请求面 ----

    @Override
    public void setRequestMethod(String method) throws java.net.ProtocolException {
        if (method == null) throw new NullPointerException();
        String upper = method.toUpperCase(Locale.ROOT);
        if (!"GET".equals(upper) && !"POST".equals(upper) && !"HEAD".equals(upper)
                && !"PUT".equals(upper) && !"DELETE".equals(upper)) {
            throw new java.net.ProtocolException("Invalid HTTP method: " + method);
        }
        this.requestMethod = upper;
    }

    @Override
    public String getRequestMethod() {
        return requestMethod != null ? requestMethod : (doOutput ? "POST" : "GET");
    }

    @Override
    public void setInstanceFollowRedirects(boolean followRedirects) {
        this.followRedirects = followRedirects;
    }

    @Override
    public boolean getInstanceFollowRedirects() {
        return followRedirects;
    }

    @Override
    public boolean usingProxy() {
        return false;
    }

    @Override
    public void setRequestProperty(String key, String value) {
        if (connected) throw new IllegalStateException("Already connected");
        requestHeaders.remove(key);
        addRequestProperty(key, value);
    }

    @Override
    public void addRequestProperty(String key, String value) {
        if (connected) throw new IllegalStateException("Already connected");
        List<String> values = requestHeaders.get(key);
        if (values == null) {
            values = new ArrayList<>();
            requestHeaders.put(key, values);
        }
        values.add(value);
    }

    @Override
    public String getRequestProperty(String key) {
        List<String> values = requestHeaders.get(key);
        return values == null || values.isEmpty() ? null : values.get(0);
    }

    // ---- 连接与响应 ----

    @Override
    public void connect() throws IOException {
        if (connected) return;
        try {
            doConnect(url, 0);
        } catch (IOException e) {
            android.util.Log.w("NestVmHttp", "connect failed " + url.getHost() + url.getPath() + ": " + e);
            throw e;
        }
        connected = true;
    }

    private void doConnect(URL target, int redirects) throws IOException {
        String host = target.getHost();
        int port = target.getPort() != -1 ? target.getPort() : target.getDefaultPort();
        int connectTimeout = getConnectTimeout();
        int readTimeout = getReadTimeout();
        int connTimeout = connectTimeout > 0 ? connectTimeout : 15000;
        int readTimeoutMs = readTimeout > 0 ? readTimeout : 30000;
        boolean https = "https".equals(target.getProtocol());
        String method = getRequestMethod();
        String connHdr = firstHeaderValue("connection");
        requestClose = connHdr != null
                && connHdr.toLowerCase(Locale.ROOT).contains("close");

        SSLSocketFactory factory = null;
        boolean factoryPoolable = true;
        String tlsHost = host;
        if (https) {
            // AOSP HttpsURLConnection 语义：使用 connection 上设置的
            // SSLSocketFactory（如 SSLCertificateSocketFactory / TlsSniSocketFactory），
            // 先在带 connectTimeout 的明文 Socket 上连接，再由工厂包成 SSLSocket。
            // VM 自带桥接工厂直接走宿主 TLS 栈，避免多余明文连接。
            factory = getSSLSocketFactory();
            if (factory == null) {
                factory = (SSLSocketFactory) SSLSocketFactory.getDefault();
            }
            // 自定义 SSLSocketFactory（如 anet 的 TlsSniSocketFactory）只是包装
            // SNI/握手；连接建立后仍是标准 SSLSocket，可按同一主机+工厂类别复用。
            factoryPoolable = true;
            // IP 直连 URL 携带显式 Host 头时，TLS SNI 与证书校验应使用 Host
            // 中的主机名而不是 IP 字面量，这与标准 HTTP 虚拟主机语义一致。
            String explicitHost = firstHeaderValue("host");
            if (explicitHost != null && isIpLiteral(host)) {
                String h = explicitHost.trim();
                int colon = h.lastIndexOf(':');
                if (colon > 0 && h.indexOf(':') == colon) h = h.substring(0, colon);
                if (!h.isEmpty()) tlsHost = h;
            }
        }

        String explicitHost = firstHeaderValue("host");
        String virtualHost = host;
        if (explicitHost != null && !explicitHost.trim().isEmpty()) {
            String h = explicitHost.trim().toLowerCase(Locale.ROOT);
            int colon = h.lastIndexOf(':');
            if (colon > 0 && h.indexOf(':') == colon) h = h.substring(0, colon);
            if (!h.isEmpty()) virtualHost = h;
        } else {
            virtualHost = host == null ? "" : host.toLowerCase(Locale.ROOT);
        }
        String tlsKey = https ? (tlsHost == null ? "" : tlsHost.toLowerCase(Locale.ROOT)) : "";
        // IP 直连伴随显式 Host 时，按 SNI 主机名与目标主机名构造池键，
        // 使相同虚拟主机的请求可复用同一连接，与标准 HTTP 连接池语义一致。
        String key = (https ? "https" : "http") + "|" + (https ? tlsKey : host) + "|"
                + virtualHost + "|" + port + "|"
                + (https && factory != null ? factory.getClass().getName() : "");
        poolKey = key;
        requestOut = null;
        chunkedRequest = false;
        deferredRequest = false;
        pendingHead = null;
        requestFinished = false;
        releasedToPool = false;
        responseReusable = false;
        socketReused = false;
        responseParsed = false;
        responseCode = -1;
        responseMessage = "";
        responseHeaders.clear();
        headerKeyOrder.clear();
        headerValueOrder.clear();
        bodyStream = null;

        boolean allowKeepAlive = !requestClose && factoryPoolable && !skipPoolOnce;
        skipPoolOnce = false;
        httpsConnection = https;
        if (allowKeepAlive) {
            IdleConnection idle = ConnectionPool.acquire(key);
            if (idle != null) {
                socket = idle.socket;
                socketIn = idle.in;
                socketOut = idle.out;
                socketReused = true;
                try {
                    socket.setSoTimeout(readTimeoutMs);
                } catch (IOException ignored) {
                }
            }
        }

        if (socket != null) {
            android.util.Log.i("NestVmHttp", "reuse " + target.getHost() + target.getPath()
                    + " tls=" + (socket instanceof SSLSocket));
        } else {
            android.util.Log.i("NestVmHttp", "connect " + target.getHost() + target.getPath());
            Socket fresh = openFreshSocket(host, port, https, factory, tlsHost,
                    connTimeout, readTimeoutMs);
            socket = fresh;
            socketIn = fresh.getInputStream();
            socketOut = fresh.getOutputStream();
        }

        boolean hasContentLength = firstHeaderValue("content-length") != null;
        boolean hasTransferEncoding = firstHeaderValue("transfer-encoding") != null;
        pendingHead = buildRequestHead(method, target, host);
        if (doOutput && !hasContentLength && !hasTransferEncoding) {
            // AOSP/OkHttp HttpURLConnection 语义：未显式指定 Content-Length/chunked
            // 时先缓冲请求体，getResponseCode() 前统一补 Content-Length 再发送。
            deferredRequest = true;
            requestOut = new DebugBAOS();
            return;
        }
        if (hasTransferEncoding) {
            String te = firstHeaderValue("transfer-encoding");
            chunkedRequest = te != null && te.toLowerCase(Locale.ROOT).contains("chunked");
        }
        try {
            writeRequestHead();
        } catch (IOException e) {
            // 复用池里的连接可能已被对端静默关闭；只对可安全重试的无请求体
            // 幂等请求回退为新建连接，POST/有 body 不做隐式重放。
            if (socketReused && !doOutput && isIdempotentMethod(method)) {
                android.util.Log.i("NestVmHttp", "reuse-stale retry-fresh " + host + target.getPath());
                closeActiveSocket();
                Socket fresh = openFreshSocket(host, port, https, factory, tlsHost,
                        connTimeout, readTimeoutMs);
                socket = fresh;
                socketIn = fresh.getInputStream();
                socketOut = fresh.getOutputStream();
                socketReused = false;
                writeRequestHead();
            } else {
                closeActiveSocket();
                throw e;
            }
        }
        if (doOutput) {
            requestOut = chunkedRequest ? new ChunkedOutputStream(socketOut)
                    : new RequestOutputStream(socketOut);
        } else {
            requestOut = socketOut;
        }
        // 响应不在 connect 阶段读取：POST 需要调用方先通过 getOutputStream()
        // 写请求体，再调用 getResponseCode()/getInputStream() 触发响应解析。
        // 旧实现 connect 即 parseResponseHead()，POST 时服务端在等 body、客户端
        // 在等响应头，直至 readTimeout（anet amdc 策略请求 20s 超时的根因）。
    }

    private static boolean isIdempotentMethod(String method) {
        return "GET".equals(method) || "HEAD".equals(method) || "OPTIONS".equals(method);
    }

    private Socket openFreshSocket(String host, int port, boolean https,
                                   SSLSocketFactory factory, String tlsHost,
                                   int connTimeout, int readTimeoutMs) throws IOException {
        Socket s;
        if (https) {
            if (factory instanceof javax.net.ssl.BridgedSSLSocketFactory) {
                s = factory.createSocket(tlsHost, port);
            } else {
                Socket raw = new Socket();
                try {
                    raw.connect(new InetSocketAddress(host, port), connTimeout);
                    raw.setSoTimeout(readTimeoutMs);
                    s = factory.createSocket(raw, tlsHost, port, true);
                } catch (IOException e) {
                    closeQuietly(raw);
                    throw e;
                }
            }
        } else {
            s = new Socket();
            try {
                s.connect(new InetSocketAddress(host, port), connTimeout);
            } catch (IOException e) {
                closeQuietly(s);
                throw e;
            }
        }
        try {
            s.setSoTimeout(readTimeoutMs);
            if (s instanceof SSLSocket) ((SSLSocket) s).startHandshake();
        } catch (IOException e) {
            closeQuietly(s);
            throw e;
        }
        return s;
    }

    private void writeRequestHead() throws IOException {
        StringBuilder head = new StringBuilder(pendingHead);
        if (chunkedRequest) head.append("Transfer-Encoding: chunked\r\n");
        head.append("\r\n");
        socketOut.write(head.toString().getBytes("ISO-8859-1"));
        socketOut.flush();
    }

    private String buildRequestHead(String method, URL target, String host) {
        String file = target.getFile();
        if (file == null || file.isEmpty()) file = "/";
        StringBuilder head = new StringBuilder();
        head.append(method).append(' ').append(file).append(" HTTP/1.1\r\n");
        String explicitHost = firstHeaderValue("host");
        head.append("Host: ").append(explicitHost != null ? explicitHost
                : (target.getPort() != -1 ? host + ":" + target.getPort() : host)).append("\r\n");
        head.append(requestClose ? "Connection: close\r\n" : "Connection: keep-alive\r\n");
        if (firstHeaderValue("accept-encoding") == null) {
            // AOSP HttpURLConnection(OkHttp BridgeInterceptor) 默认透明 gzip；
            // createBodyStream 已负责解压并剥离 Content-Encoding/Length。
            head.append("Accept-Encoding: gzip\r\n");
        }
        if (firstHeaderValue("user-agent") == null) {
            head.append("User-Agent: nestvm/1.0\r\n");
        }
        if (doOutput && firstHeaderValue("content-type") == null
                && ("POST".equals(method) || "PUT".equals(method) || "PATCH".equals(method))) {
            // Android HttpURLConnection：doOutput 且未显式设置时默认表单类型
            head.append("Content-Type: application/x-www-form-urlencoded\r\n");
        }
        boolean hasCookie = false;
        for (Map.Entry<String, List<String>> entry : requestHeaders.entrySet()) {
            String lower = entry.getKey().toLowerCase(Locale.ROOT);
            if ("host".equals(lower) || "connection".equals(lower)) {
                continue;
            }
            if ("cookie".equals(lower)) hasCookie = true;
            for (String value : entry.getValue()) {
                head.append(entry.getKey()).append(": ").append(value).append("\r\n");
            }
        }
        // AOSP HttpURLConnection(OkHttp) 会自动读写默认 CookieHandler；缺少
        // Cookie 会让 render/conf、tmc 与 api/data 的会话校验不一致。
        if (!hasCookie) {
            try {
                java.net.CookieHandler handler = java.net.CookieHandler.getDefault();
                if (handler != null) {
                    Map<String, List<String>> cookies =
                            handler.get(target.toURI(), Collections.emptyMap());
                    if (cookies != null) {
                        for (Map.Entry<String, List<String>> e : cookies.entrySet()) {
                            for (String value : e.getValue()) {
                                head.append(e.getKey()).append(": ").append(value).append("\r\n");
                            }
                        }
                    }
                }
            } catch (Exception ignored) {
            }
        }
        return head.toString();
    }

    private String firstHeaderValue(String lowerName) {
        for (Map.Entry<String, List<String>> entry : requestHeaders.entrySet()) {
            if (entry.getKey().toLowerCase(Locale.ROOT).equals(lowerName)) {
                List<String> values = entry.getValue();
                return values.isEmpty() ? null : values.get(0);
            }
        }
        return null;
    }

    private boolean isSceneRecommendPath() {
        String p = url.getPath();
        return p != null && (p.contains("/ws/shield/scene/recommend") ||
                p.contains("/ws/shield/nest/updatable/v2/scene") ||
                p.contains("/ws/mps/scene"));
    }

    private void logScenePayload(String tag, byte[] data) {
        try {
            String text = data == null ? "" : new String(data, "UTF-8");
            android.util.Log.i("NestVmSceneDbg", tag + " len=" + (data == null ? 0 : data.length)
                    + " body=" + text.replace("\r", "").replace("\n", "|"));
        } catch (Throwable ignored) {
        }
    }

    private void finishRequest() throws IOException {
        if (requestFinished) return;
        requestFinished = true;
        OutputStream out = requestOut;
        if (deferredRequest && out instanceof java.io.ByteArrayOutputStream) {
            byte[] body = ((java.io.ByteArrayOutputStream) out).toByteArray();
            if (isSceneRecommendPath()) {
                try {
                    android.util.Log.i("NestVmSceneDbg", "REQ head="
                            + pendingHead.replace("\r", "").replace("\n", "|"));
                    StringBuilder st = new StringBuilder();
                    for (StackTraceElement e : new Throwable().getStackTrace()) {
                        st.append(e.toString()).append(" <- ");
                        if (st.length() > 1500) break;
                    }
                    android.util.Log.i("NestVmSceneDbg", "STACK " + st);
                } catch (Throwable ignored) {
                }
                logScenePayload("REQ", body);
            }
            if (url.getPath() != null && url.getPath().contains("/render/api/data")) {
                try {
                    String b64 = android.util.Base64.encodeToString(body, android.util.Base64.NO_WRAP);
                    android.util.Log.i("NestVmHttp", "data-body len=" + body.length + " b64len=" + b64.length() + " tail=" + pendingHead.substring(Math.max(0, pendingHead.length() - 80)).replace("\r\n", "|"));
                    for (int off = 0, seq = 0; off < b64.length(); off += 320, seq++) {
                        android.util.Log.i("NestVmHttp", "data-b64 " + seq + " " + b64.substring(off, Math.min(b64.length(), off + 320)));
                    }
                    for (int off = 0, seq = 0; off < pendingHead.length(); off += 400, seq++) {
                        android.util.Log.i("NestVmHttp", "data-head " + seq + " " + pendingHead.substring(off, Math.min(pendingHead.length(), off + 400)).replace("\r", "").replace("\n", "|"));
                    }
                    StringBuilder hs = new StringBuilder();
                    for (Map.Entry<String, List<String>> e : requestHeaders.entrySet()) {
                        hs.append(e.getKey()).append(':').append(e.getValue()).append("\n");
                    }
                    hs.append("HOSTLINE:").append(pendingHead, pendingHead.indexOf("Host:"), pendingHead.indexOf("Host:") + 60).append("\n");
                    String h64 = android.util.Base64.encodeToString(hs.toString().getBytes("UTF-8"), android.util.Base64.NO_WRAP);
                    for (int off = 0, seq = 0; off < h64.length(); off += 320, seq++) {
                        android.util.Log.i("NestVmHttp", "data-hdr64 " + seq + " " + h64.substring(off, Math.min(h64.length(), off + 320)));
                    }
                } catch (Throwable ignored) {
                }
            }
            StringBuilder head = new StringBuilder(pendingHead);
            head.append("Content-Length: ").append(body.length).append("\r\n\r\n");
            socketOut.write(head.toString().getBytes("ISO-8859-1"));
            if (body.length > 0) socketOut.write(body);
            socketOut.flush();
            return;
        }
        if (out instanceof ChunkedOutputStream) {
            ChunkedOutputStream cos = (ChunkedOutputStream) out;
            cos.finish();
        } else if (out != null) {
            out.flush();
        }
    }

    private void parseResponseOnce() throws IOException {
        connect();
        if (responseParsed) return;
        boolean canRetryStale = socketReused && !doOutput
                && isIdempotentMethod(getRequestMethod());
        try {
            finishRequest();
            parseResponseHead();
        } catch (IOException e) {
            if (canRetryStale && !retriedFresh) {
                // 复用的空闲连接可能刚被服务端关闭：写成功但读响应头立即 EOF。
                // 对无请求体的幂等请求自动换新连接重试一次（OkHttp 同款行为）。
                retriedFresh = true;
                skipPoolOnce = true;
                android.util.Log.i("NestVmHttp", "reuse-read-retry " + url.getHost()
                        + url.getPath() + ": " + e);
                closeActiveSocket();
                resetResponseState();
                doConnect(url, 0);
                connected = true;
                finishRequest();
                parseResponseHead();
            } else {
                closeActiveSocket();
                android.util.Log.w("NestVmHttp", "parse head failed " + url.getHost() + url.getPath() + ": " + e);
                throw e;
            }
        }
        if (url.getPath() != null && (url.getPath().contains("render") || url.getPath().contains("mps"))) {
            android.util.Log.i("NestVmHttp", "resp " + url.getPath() + " code=" + responseCode
                    + " len=" + header("Content-Length") + " te=" + header("Transfer-Encoding")
                    + " ce=" + header("Content-Encoding") + " body=" + (bodyStream != null ? bodyStream.available() : -1)
                    + " keepalive=" + responseReusable);
        }
        int redirects = 0;
        while (followRedirects && isRedirect(responseCode) && redirects < 5) {
            String location = header("location");
            if (location == null || location.isEmpty()) break;
            URL next = new URL(url, location);
            closeActiveSocket();
            resetResponseState();
            doConnect(next, redirects + 1);
            connected = true;
            finishRequest();
            parseResponseHead();
            redirects++;
        }
    }

    private void resetResponseState() {
        requestOut = null;
        deferredRequest = false;
        pendingHead = null;
        requestFinished = false;
        responseCode = -1;
        responseMessage = "";
        responseHeaders.clear();
        headerKeyOrder.clear();
        headerValueOrder.clear();
        bodyStream = null;
        responseParsed = false;
        responseReusable = false;
        releasedToPool = false;
        socketReused = false;
    }

    private static boolean isIpLiteral(String host) {
        if (host == null || host.isEmpty()) return false;
        if (host.indexOf(':') >= 0) return true;
        for (int i = 0; i < host.length(); i++) {
            char c = host.charAt(i);
            if ((c < '0' || c > '9') && c != '.') return false;
        }
        return true;
    }

    private static boolean isRedirect(int code) {
        return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
    }

    private void parseResponseHead() throws IOException {
        responseHeaders.clear();
        headerKeyOrder.clear();
        headerValueOrder.clear();
        responseParsed = false;
        responseReusable = false;
        bodyStream = null;
        String statusLine = readLine(socketIn);
        if (statusLine == null) {
            closeActiveSocket();
            throw new EOFException("unexpected end of stream");
        }
        // "HTTP/1.1 200 OK"
        int sp1 = statusLine.indexOf(' ');
        if (sp1 < 0 || !statusLine.startsWith("HTTP/")) {
            closeActiveSocket();
            throw new IOException("invalid HTTP response: " + statusLine);
        }
        boolean http11 = statusLine.startsWith("HTTP/1.1");
        int sp2 = statusLine.indexOf(' ', sp1 + 1);
        String codeText = sp2 < 0 ? statusLine.substring(sp1 + 1)
                : statusLine.substring(sp1 + 1, sp2);
        try {
            responseCode = Integer.parseInt(codeText.trim());
        } catch (NumberFormatException e) {
            closeActiveSocket();
            throw new IOException("invalid status code: " + statusLine);
        }
        responseMessage = sp2 < 0 ? "" : statusLine.substring(sp2 + 1);
        // 响应头
        while (true) {
            String line = readLine(socketIn);
            if (line == null) {
                closeActiveSocket();
                throw new EOFException("unexpected end of headers");
            }
            if (line.isEmpty()) break;
            int colon = line.indexOf(':');
            if (colon <= 0) continue;
            String key = line.substring(0, colon).trim();
            String value = line.substring(colon + 1).trim();
            String lower = key.toLowerCase(Locale.ROOT);
            List<String> list = responseHeaders.get(lower);
            if (list == null) {
                list = new ArrayList<>();
                responseHeaders.put(lower, list);
            }
            list.add(value);
            headerKeyOrder.add(key);
            headerValueOrder.add(value);
        }
        String respConnection = header("Connection");
        String rcLower = respConnection == null ? "" : respConnection.toLowerCase(Locale.ROOT);
        boolean respClose = rcLower.contains("close");
        boolean respKeepAlive = rcLower.contains("keep-alive");
        String teLower = header("Transfer-Encoding") == null ? ""
                : header("Transfer-Encoding").toLowerCase(Locale.ROOT);
        boolean framingKnown = "HEAD".equals(getRequestMethod()) || responseCode == 204
                || responseCode == 304 || teLower.contains("chunked")
                || header("Content-Length") != null;
        responseReusable = !requestClose && !respClose
                && (http11 || respKeepAlive) && framingKnown;
        responseParsed = true;
        try {
            java.net.CookieHandler handler = java.net.CookieHandler.getDefault();
            if (handler != null) handler.put(url.toURI(), responseHeaders);
        } catch (Exception ignored) {
        }
        bodyStream = createBodyStream();
        // AOSP/OkHttp 透明 gzip 语义：仅当请求未显式设置 Accept-Encoding、由底层代加的
        // gzip 才透明解压并剥离 Content-Encoding/Content-Length。调用方自己声明
        // Accept-Encoding: gzip 时保留压缩体与响应头，由调用方自行解压
        // （与 OkHttp BridgeInterceptor 一致，避免调用方按头再次解压已解压数据）。
        String requestAcceptEncoding = firstHeaderValue("accept-encoding");
        String ceHeader = header("Content-Encoding");
        if (requestAcceptEncoding == null
                && ceHeader != null && ceHeader.toLowerCase(Locale.ROOT).contains("gzip")) {
            try {
                java.util.zip.GZIPInputStream gz = new java.util.zip.GZIPInputStream(bodyStream);
                java.io.ByteArrayOutputStream plain = new java.io.ByteArrayOutputStream(16 * 1024);
                byte[] gbuf = new byte[8192];
                int gn;
                while ((gn = gz.read(gbuf, 0, gbuf.length)) >= 0) {
                    if (gn > 0) plain.write(gbuf, 0, gn);
                }
                bodyStream = new java.io.ByteArrayInputStream(plain.toByteArray());
                responseHeaders.remove("content-encoding");
                responseHeaders.remove("content-length");
            } catch (IOException e) {
                // 非合法 gzip 体保持原始字节。
            }
        }
    }

    private final List<String> headerKeyOrder = new ArrayList<>();
    private final List<String> headerValueOrder = new ArrayList<>();

    private InputStream createBodyStream() throws IOException {
        if ("HEAD".equals(getRequestMethod()) || responseCode == 204 || responseCode == 304) {
            maybeReleaseToPool();
            return new java.io.ByteArrayInputStream(new byte[0]);
        }
        // 响应体立即完整读入内存：FileDownloader/zcloud 的落盘/MD5 校验依赖
        // 字节完整性，缓冲化避免流式读取路径的边界瑕疵（文件量级 MB 内）。
        java.io.ByteArrayOutputStream buffer = new java.io.ByteArrayOutputStream(16 * 1024);
        String transferEncoding = header("Transfer-Encoding");
        if (transferEncoding != null
                && transferEncoding.toLowerCase(Locale.ROOT).contains("chunked")) {
            ChunkedInputStream chunked = new ChunkedInputStream(socketIn);
            byte[] buf = new byte[8192];
            int n;
            try {
                while ((n = chunked.read(buf, 0, buf.length)) >= 0) {
                    if (n > 0) buffer.write(buf, 0, n);
                }
            } catch (IOException e) {
                closeActiveSocket();
                throw e;
            }
            if (responseReusable) maybeReleaseToPool(); else closeActiveSocket();
            if (isSceneRecommendPath()) logScenePayload("RESP", buffer.toByteArray());
            return new java.io.ByteArrayInputStream(buffer.toByteArray());
        }
        long want = -1;
        String contentLength = header("Content-Length");
        if (contentLength != null) {
            try {
                want = Long.parseLong(contentLength.trim());
            } catch (NumberFormatException ignored) {
            }
        }
        byte[] buf = new byte[8192];
        long got = 0;
        try {
            if (want >= 0) {
                while (got < want) {
                    int ask = (int) Math.min(buf.length, want - got);
                    int n = socketIn.read(buf, 0, ask);
                    if (n < 0) break;
                    if (n == 0) continue;
                    buffer.write(buf, 0, n);
                    got += n;
                }
            } else {
                // 无 Content-Length 且非 chunked：只能读到 EOF，连接不可复用。
                while (true) {
                    int n = socketIn.read(buf, 0, buf.length);
                    if (n < 0) break;
                    if (n == 0) continue;
                    buffer.write(buf, 0, n);
                    got += n;
                }
            }
        } catch (IOException e) {
            closeActiveSocket();
            throw e;
        }
        if (want >= 0 && got == want && responseReusable) {
            maybeReleaseToPool();
        } else {
            // 长度不足（对端提前断）/close-delimited 响应：连接已不可复用。
            closeActiveSocket();
        }
        if (isSceneRecommendPath()) logScenePayload("RESP", buffer.toByteArray());
        return new java.io.ByteArrayInputStream(buffer.toByteArray());
    }

    private void maybeReleaseToPool() {
        if (!responseReusable || releasedToPool) return;
        Socket s = socket;
        if (s == null) return;
        if (s.isClosed() || s.isInputShutdown() || s.isOutputShutdown()) {
            closeActiveSocket();
            return;
        }
        ConnectionPool.release(poolKey, s, socketIn, socketOut, httpsConnection);
        socket = null;
        socketIn = null;
        socketOut = null;
        requestOut = null;
        releasedToPool = true;
    }

    private void closeActiveSocket() {
        if (releasedToPool) {
            // 连接已经交给空闲池，这里不能再关闭池中的 socket。
            socket = null;
            socketIn = null;
            socketOut = null;
            releasedToPool = false;
            return;
        }
        closeQuietly(socket);
        socket = null;
        socketIn = null;
        socketOut = null;
    }

    private String header(String name) {
        List<String> values = responseHeaders.get(name.toLowerCase(Locale.ROOT));
        return values == null || values.isEmpty() ? null : values.get(0);
    }

    private static String readLine(InputStream in) throws IOException {
        StringBuilder sb = new StringBuilder(64);
        int c;
        while ((c = in.read()) != -1) {
            if (c == '\n') {
                int len = sb.length();
                if (len > 0 && sb.charAt(len - 1) == '\r') sb.setLength(len - 1);
                return sb.toString();
            }
            sb.append((char) c);
        }
        return sb.length() == 0 ? null : sb.toString();
    }

    private void ensureResponse() throws IOException {
        parseResponseOnce();
    }

    @Override
    public int getResponseCode() throws IOException {
        ensureResponse();
        return responseCode;
    }

    @Override
    public String getResponseMessage() throws IOException {
        ensureResponse();
        return responseMessage;
    }

    @Override
    public String getHeaderFieldKey(int n) {
        if (n < 0 || n >= headerKeyOrder.size()) return null;
        return headerKeyOrder.get(n);
    }

    @Override
    public String getHeaderField(int n) {
        if (n < 0 || n >= headerValueOrder.size()) return null;
        return headerValueOrder.get(n);
    }

    @Override
    public String getHeaderField(String name) {
        if (name == null) return null;
        return header(name);
    }

    @Override
    public Map<String, List<String>> getHeaderFields() {
        return Collections.unmodifiableMap(responseHeaders);
    }

    @Override
    public long getHeaderFieldLong(String name, long defaultValue) {
        String value = header(name);
        if (value == null) return defaultValue;
        try {
            return Long.parseLong(value.trim());
        } catch (NumberFormatException e) {
            return defaultValue;
        }
    }

    /**
     * AOSP/OkHttp 透明 gzip 语义：Content-Encoding: gzip 时 getInputStream()
     * 返回解压后的字节流（调用方按明文 JSON/文本解析，不感知传输压缩）。
     */
    private InputStream decodedBodyStream() {
        return bodyStream;
    }

    @Override
    public InputStream getInputStream() throws IOException {
        ensureResponse();
        if (responseCode >= 400) {
            throw new IOException("Server returned HTTP " + responseCode);
        }
        return decodedBodyStream();
    }

    @Override
    public InputStream getErrorStream() {
        try {
            ensureResponse();
        } catch (IOException e) {
            return null;
        }
        return responseCode >= 400 ? decodedBodyStream() : null;
    }

    @Override
    public OutputStream getOutputStream() throws IOException {
        if (!doOutput) {
            throw new java.net.ProtocolException(
                    "cannot write to a URLConnection if doOutput=false - call setDoOutput(true)");
        }
        if (!connected) connect();
        return requestOut != null ? requestOut : socketOut;
    }

    @Override
    public void disconnect() {
        disconnectSocket();
    }

    private void disconnectSocket() {
        if (releasedToPool) {
            // 响应已完整读完并交回空闲池：disconnect 不再杀掉可复用的 keep-alive
            // 连接（与 OkHttp HttpURLConnection 语义一致），仅清理本连接对象。
            socket = null;
            socketIn = null;
            socketOut = null;
            releasedToPool = false;
        } else {
            closeQuietly(socket);
            socket = null;
            socketIn = null;
            socketOut = null;
        }
        requestOut = null;
        requestFinished = false;
    }

    private static void closeQuietly(Socket s) {
        if (s == null) return;
        try {
            s.close();
        } catch (IOException ignored) {
        }
    }

    // ---- TLS 身份面（宿主 TLS 桥不暴露证书；下载链不消费） ----

    @Override
    public String getCipherSuite() {
        return "TLS";
    }

    @Override
    public Certificate[] getLocalCertificates() {
        return null;
    }

    @Override
    public Certificate[] getServerCertificates() throws SSLPeerUnverifiedException {
        return null;
    }

    public Principal getPeerPrincipal() throws SSLPeerUnverifiedException {
        return null;
    }

    // ---- 响应体流 ----

    private static final class FixedLengthInputStream extends InputStream {
        private final InputStream in;
        private long remaining;

        FixedLengthInputStream(InputStream in, long length) {
            this.in = in;
            this.remaining = length;
        }

        @Override
        public int read() throws IOException {
            if (remaining <= 0) return -1;
            int c = in.read();
            if (c >= 0) remaining--;
            return c;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (remaining <= 0) return -1;
            int want = (int) Math.min(len, remaining);
            int n = in.read(b, off, want);
            if (n > 0) remaining -= n;
            return n;
        }

        @Override
        public int available() {
            return (int) Math.min(Integer.MAX_VALUE, Math.max(0, remaining));
        }
    }

    private static final class ChunkedInputStream extends InputStream {
        private final InputStream in;
        private long chunkRemaining;
        private boolean eof;

        ChunkedInputStream(InputStream in) {
            this.in = in;
        }

        private boolean nextChunk() throws IOException {
            if (eof) return false;
            if (chunkRemaining > 0) return true;
            String line = readLine(in);
            if (line == null) {
                eof = true;
                return false;
            }
            int semicolon = line.indexOf(';');
            if (semicolon >= 0) line = line.substring(0, semicolon);
            line = line.trim();
            if (line.isEmpty()) {
                // 上一 chunk 结束的 CRLF
                line = readLine(in);
                if (line == null) {
                    eof = true;
                    return false;
                }
            }
            long size;
            try {
                size = Long.parseLong(line, 16);
            } catch (NumberFormatException e) {
                throw new IOException("invalid chunk size: " + line);
            }
            if (size == 0) {
                // trailer headers
                while (true) {
                    String trailer = readLine(in);
                    if (trailer == null || trailer.isEmpty()) break;
                }
                eof = true;
                return false;
            }
            chunkRemaining = size;
            return true;
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            int n = read(one, 0, 1);
            return n < 0 ? -1 : one[0] & 0xFF;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (!nextChunk()) return -1;
            int want = (int) Math.min(len, chunkRemaining);
            int n = in.read(b, off, want);
            if (n > 0) {
                chunkRemaining -= n;
                if (chunkRemaining == 0) {
                    // 丢弃 chunk 尾部 CRLF
                    readLine(in);
                }
            }
            return n;
        }
    }

    private static final class DebugBAOS extends java.io.ByteArrayOutputStream {
        DebugBAOS() { super(256); }

        @Override
        public synchronized void write(byte[] b, int off, int len) {
            super.write(b, off, len);
        }

        @Override
        public synchronized void write(int b) {
            super.write(b);
        }
    }

    /**
     * HttpURLConnection 请求体输出流：AOSP/OkHttp 语义下调用方 close() 仅表示
     * 请求体写完（后续还要读响应头/响应体），绝不能连带关闭底层 socket；
     * 底层连接由 disconnect() 关闭。
     */
    private static final class RequestOutputStream extends OutputStream {
        private final OutputStream out;
        private boolean closed;

        RequestOutputStream(OutputStream out) {
            this.out = out;
        }

        @Override
        public void write(int b) throws IOException {
            if (closed) throw new IOException("stream closed");
            out.write(b);
        }

        @Override
        public void write(byte[] b, int off, int len) throws IOException {
            if (closed) throw new IOException("stream closed");
            out.write(b, off, len);
        }

        @Override
        public void flush() throws IOException {
            out.flush();
        }

        @Override
        public void close() throws IOException {
            if (closed) return;
            closed = true;
            out.flush();
        }
    }

    private static final class ChunkedOutputStream extends OutputStream {
        private final OutputStream out;
        private boolean finished;

        ChunkedOutputStream(OutputStream out) {
            this.out = out;
        }

        private void writeChunk(byte[] b, int off, int len) throws IOException {
            if (len <= 0) return;
            out.write(Integer.toHexString(len).getBytes("ISO-8859-1"));
            out.write('\r');
            out.write('\n');
            out.write(b, off, len);
            out.write('\r');
            out.write('\n');
        }

        @Override
        public void write(int b) throws IOException {
            write(new byte[] { (byte) b }, 0, 1);
        }

        @Override
        public void write(byte[] b, int off, int len) throws IOException {
            if (finished) throw new IOException("stream closed");
            writeChunk(b, off, len);
        }

        void finish() throws IOException {
            if (finished) return;
            finished = true;
            out.write("0\r\n\r\n".getBytes("ISO-8859-1"));
            out.flush();
        }

        @Override
        public void flush() throws IOException {
            out.flush();
        }

        @Override
        public void close() throws IOException {
            // HttpURLConnection 语义：关闭请求体流只表示请求体写完，不关闭底层
            // 连接（后续还要读响应）；底层 socket 由 disconnect() 关闭。
            finish();
        }
    }
}
