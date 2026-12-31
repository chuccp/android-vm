package com.nestvm.host.platform;

import com.nestvm.host.NativeBridge;

import android.util.Base64;
import android.util.Log;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ConnectException;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketException;
import java.net.SocketTimeoutException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.PublicKey;
import java.security.cert.Certificate;
import java.security.cert.X509Certificate;
import java.util.Collection;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.atomic.AtomicLong;

import javax.net.ssl.SSLException;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSession;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/**
 * guest TLS -> 宿主真 TLS 栈 桥接线程（与 core/tls_bridge.cc / NativeBridge 配对）。
 *
 * <p>guest 的 {@code SSLSocketFactory}/SSLSocket 薄壳把 open/write/read/close 编成
 * 请求，经 {@code nativeTlsTake()} 阻塞取到本线程；本线程用宿主
 * {@link SSLSocketFactory#getDefault()} 建立真实 TLS 连接（宿主 DNS/SNI/证书链/
 * 主机名校验，不跳过校验），把结果经 {@code nativeTlsReply()} 投回 guest。
 *
 * <p>线程模型：单一分发线程 + 有界语义的 IO 线程池（每连接同一时刻至多一个
 * read/write，CLOSE 从分发线程直接关宿主 socket 以打断阻塞 read）。
 *
 * <p>线格式（小端，见 core/tls_bridge.h）：
 * <pre>
 * op = kind:u8 | id:i64 | handle:i64 | port:i32 | timeout:i32 |
 *      maxBytes:i32 | rawFd:i32 | hostLen:i32 | dataLen:i32 | host[hostLen] | data[dataLen]
 * OPEN 成功回复 data = 文本元数据（key=value 行：protocol/cipher/subject/
 * issuer/san=type|value/spki=alg|hex/addr=ip）。
 * </pre>
 */
public final class TlsBridge {
    private static final String TAG = "NestVmTls";
    private static final boolean DEBUG_IO = Log.isLoggable(TAG, Log.DEBUG);

    // 与 core/tls_bridge.h 对齐
    private static final int OP_OPEN = 1;
    private static final int OP_WRITE = 2;
    private static final int OP_READ = 3;
    private static final int OP_CLOSE = 4;
    private static final int OP_TRUST_ANCHORS = 5;

    private static final int STATUS_OK = 0;
    private static final int STATUS_EOF = 1;
    private static final int STATUS_IO_ERROR = 2;
    private static final int STATUS_TIMEOUT = 3;
    private static final int STATUS_SSL_ERROR = 4;
    private static final int STATUS_CONNECT_ERROR = 5;
    private static final int STATUS_CLOSED = 6;

    private static final int MAX_REPLY_BYTES = 64 * 1024;
    private static final byte[] EMPTY_BYTES = new byte[0];
    private static final ThreadLocal<byte[]> READ_BUFFERS =
            ThreadLocal.withInitial(() -> new byte[MAX_REPLY_BYTES]);

    // 桥接层连接上限与空闲回收（见 reapLoop 注释）。
    // 空闲阈值需长于常见 HTTP 客户端连接池（OkHttp 默认 5 分钟），否则宿主
    // 会在 guest 仍把连接视为健康空闲时把底层 TLS 句柄关掉，下一次复用请求
    // 会撞到 "TLS handle is closed"；泄漏兜底主要靠空闲阈值 + 上限。
    private static final int MAX_LIVE_CONNS = 128;
    private static final java.util.concurrent.atomic.AtomicBoolean DEBUG_OPEN_FAIL_STACK = new java.util.concurrent.atomic.AtomicBoolean(false);
    private static final long IDLE_REAP_NANOS = 360L * 1000 * 1000 * 1000;
    // 超过上限时只回收至少空闲一段时间的连接，避免把正在下载/流式读取的
    // 连接误杀（旧逻辑按最久未活跃直接淘汰，活跃连接也会被关）。
    private static final long OVER_CAP_MIN_IDLE_NANOS = 5L * 1000 * 1000 * 1000;
    private static final long REAP_INTERVAL_MS = 2000L;

    /** 连接数偏高时缩短空闲回收阈值，兼顾复用与内存/端口占用。 */
    private static long idleReapNanosFor(int live) {
        if (live > 96) return 20L * 1000 * 1000 * 1000;
        if (live > 64) return 90L * 1000 * 1000 * 1000;
        return IDLE_REAP_NANOS;
    }

    private static final Object START_LOCK = new Object();
    private static Thread bridgeThread;

    private static final AtomicLong NEXT_HANDLE = new AtomicLong();
    private static final AtomicLong DBG_REQ_N = new AtomicLong();
    private static final ConcurrentHashMap<Long, Conn> CONNS = new ConcurrentHashMap<>();

    private static final java.util.Set<Long> READ_LOG_SEEN = java.util.concurrent.ConcurrentHashMap.newKeySet();
    private static final ExecutorService IO_POOL =
            Executors.newCachedThreadPool(new ThreadFactory() {
                private final AtomicLong seq = new AtomicLong();

                @Override
                public Thread newThread(Runnable r) {
                    Thread t = new Thread(r, "nestvm-tls-io-" + seq.incrementAndGet());
                    t.setDaemon(true);
                    return t;
                }
            });

    private TlsBridge() {
    }

    /**
     * 宿主默认 SSLContext 开启客户端会话缓存（TLS ticket/会话复用）。直装
     * 应用重复建连时可恢复会话；不加这层缓存则 VM 每次 TLS 握手都是完整
     * 握手，地图/图片等短连接场景延迟差距明显。
     */
    private static void configureClientSessionCache() {
        try {
            javax.net.ssl.SSLContext def = javax.net.ssl.SSLContext.getDefault();
            javax.net.ssl.SSLSessionContext client = def.getClientSessionContext();
            if (client != null) {
                client.setSessionCacheSize(64);
                client.setSessionTimeout(3600);
            }
        } catch (Throwable ignored) {
        }
    }

    /** 幂等启动（宿主进程生命周期常驻；Activity onCreate 调用）。 */
    public static void start() {
        synchronized (START_LOCK) {
            if (bridgeThread != null && bridgeThread.isAlive()) return;
            configureClientSessionCache();
            bridgeThread = new Thread(TlsBridge::bridgeLoop, "nestvm-tls-bridge");
            bridgeThread.setDaemon(true);
            bridgeThread.start();
            Thread reaper = new Thread(TlsBridge::reapLoop, "nestvm-tls-reaper");
            reaper.setDaemon(true);
            reaper.start();
            Log.i(TAG, "bridge thread started");
        }
    }

    /**
     * 宿主连接回收（桥接层资源策略，与具体 guest 应用无关）。
     *
     * guest 侧 socket 对象被回收时不一定走 close()：本 VM 的 GC 目前把
     * Reference.referent 视为强引用，Cleaner/finalize 都触发不了，宿主连接会
     * 只增不减地堆积（实测一次会话累积到 785 条，把模拟器 I/O 线程拖到空转）。
     * 这里按两条通用口径兜底：空闲超过 IDLE_REAP_NANOS 的连接回收；存活数超过
     * MAX_LIVE_CONNS 时按最久未活跃优先回收。
     */
    private static void reapLoop() {
        for (;;) {
            try {
                Thread.sleep(REAP_INTERVAL_MS);
            } catch (InterruptedException e) {
                return;
            }
            try {
                reapOnce();
            } catch (Throwable t) {
                Log.w(TAG, "reap failed " + describeError(t));
            }
        }
    }

    private static void reapOnce() {
        final long now = System.nanoTime();
        final long idleLimit = idleReapNanosFor(CONNS.size());
        int idleReaped = 0;
        int overReaped = 0;
        for (java.util.Map.Entry<Long, Conn> e : new java.util.ArrayList<>(CONNS.entrySet())) {
            Conn conn = e.getValue();
            if (conn == null) continue;
            if (now - conn.lastActivityNanos > idleLimit && CONNS.remove(e.getKey(), conn)) {
                conn.closeQuietly();
                idleReaped++;
            }
        }
        if (CONNS.size() > MAX_LIVE_CONNS) {
            java.util.ArrayList<java.util.Map.Entry<Long, Conn>> rest =
                    new java.util.ArrayList<>(CONNS.entrySet());
            rest.sort((a, b) -> Long.compare(a.getValue().lastActivityNanos,
                    b.getValue().lastActivityNanos));
            for (java.util.Map.Entry<Long, Conn> e : rest) {
                if (CONNS.size() <= MAX_LIVE_CONNS) break;
                Conn conn = e.getValue();
                if (conn == null) continue;
                if (now - conn.lastActivityNanos < OVER_CAP_MIN_IDLE_NANOS) continue;
                if (CONNS.remove(e.getKey(), conn)) {
                    conn.closeQuietly();
                    overReaped++;
                }
            }
        }
        if (idleReaped > 0 || overReaped > 0) {
            Log.i(TAG, "reaped idle=" + idleReaped + " over-cap=" + overReaped
                    + " conns=" + CONNS.size());
        }
    }

    private static void bridgeLoop() {
        for (;;) {
            byte[] op;
            try {
                op = NativeBridge.nativeTlsTake();
            } catch (Throwable t) {
                Log.e(TAG, "nativeTlsTake failed", t);
                break;
            }
            if (op == null) {
                Log.i(TAG, "bridge thread exiting (native shutdown)");
                break;
            }
            try {
                dispatch(op);
            } catch (Throwable t) {
                Log.e(TAG, "dispatch failed", t);
            }
        }
        for (Conn conn : CONNS.values()) conn.closeQuietly();
        CONNS.clear();
    }

    private static void dispatch(byte[] op) {
        if (op == null || op.length < 1 + 8 + 8 + 4 + 4 + 4 + 4 + 4 + 4) {
            Log.w(TAG, "malformed op (" + (op == null ? -1 : op.length) + " bytes)");
            return;
        }
        ByteBuffer buf = ByteBuffer.wrap(op).order(ByteOrder.LITTLE_ENDIAN);
        int kind = buf.get() & 0xFF;
        long id = buf.getLong();
        long handle = buf.getLong();
        int port = buf.getInt();
        int timeoutMs = buf.getInt();
        int maxBytes = buf.getInt();
        int rawFd = buf.getInt();
        int hostLen = buf.getInt();
        int dataLen = buf.getInt();
        if (hostLen < 0 || dataLen < 0 || hostLen > buf.remaining()
                || dataLen > buf.remaining() - hostLen) {
            reply(id, STATUS_IO_ERROR, 0, "malformed TLS op lengths");
            return;
        }
        // 请求体直接引用 op 数组切片，避免每次 TLS op 都复制 host/data 两份数组
        //（读/写热路径按 16-64KB 分配会持续制造 LOS 垃圾与 GC 停顿）。
        final int bodyOffset = buf.position();
        final int dataOffset = bodyOffset + hostLen;
        String host = hostLen <= 0 ? ""
                : new String(op, bodyOffset, hostLen, StandardCharsets.UTF_8);

        switch (kind) {
            case OP_OPEN: {
                final String target = host;
                final int targetPort = port;
                final int connectTimeout = timeoutMs;
                final int guestFd = kind == OP_OPEN ? rawFd : -1;
                final String alpn = dataLen <= 0 ? ""
                        : new String(op, dataOffset, dataLen, StandardCharsets.UTF_8);
                IO_POOL.execute(() -> doOpen(id, target, targetPort, connectTimeout, alpn, guestFd));
                break;
            }
            case OP_WRITE: {
                Conn conn = CONNS.get(handle);
                if (conn == null) {
                    Log.w(TAG, "write handle=" + handle + " closed (no conn)");
                    reply(id, STATUS_CLOSED, handle, "TLS handle is closed");
                    break;
                }
                final byte[] writeBuf = op;
                final int writeOff = dataOffset;
                final int writeLen = dataLen;
                IO_POOL.execute(() -> {
                    try {
                        conn.write(writeBuf, writeOff, writeLen);
                        reply(id, STATUS_OK, 0, (byte[]) null);
                    } catch (Throwable t) {
                        Log.w(TAG, "write failed handle=" + handle + " " + describeError(t));
                        reply(id, statusFor(t), 0, describeError(t));
                    }
                });
                break;
            }
            case OP_READ: {
                Conn conn = CONNS.get(handle);
                if (conn == null) {
                    Log.w(TAG, "read handle=" + handle + " closed (no conn)");
                    reply(id, STATUS_CLOSED, handle, "TLS handle is closed");
                    break;
                }
                final int readTimeout = timeoutMs;
                final int want = maxBytes <= 0 ? 8192 : Math.min(maxBytes, MAX_REPLY_BYTES);
                if (DEBUG_IO && READ_LOG_SEEN.add(handle)) {
                    Log.d(TAG, "ROP h=" + handle + " " + host + " want=" + want + " t=" + readTimeout);
                }
                IO_POOL.execute(() -> {
                    try {
                        byte[] buffer = READ_BUFFERS.get();
                        int n = conn.readInto(buffer, want, readTimeout);
                        if (n < 0) {
                            reply(id, STATUS_EOF, 0, (byte[]) null);
                        } else if (n == 0) {
                            reply(id, STATUS_OK, 0, EMPTY_BYTES);
                        } else {
                            try {
                                NativeBridge.nativeTlsReplySlice(
                                        id, STATUS_OK, 0, buffer, 0, n);
                            } catch (Throwable t) {
                                Log.e(TAG, "nativeTlsReply failed id=" + id, t);
                            }
                        }
                    } catch (Throwable t) {
                        Log.w(TAG, "read failed handle=" + handle + " timeout=" + readTimeout + " " + describeError(t));
                        reply(id, statusFor(t), 0, describeError(t));
                    }
                });
                break;
            }
            case OP_CLOSE: {
                Conn conn = CONNS.remove(handle);
                if (conn != null) conn.closeQuietly();
                reply(id, STATUS_OK, handle, (byte[]) null);
                break;
            }
            case OP_TRUST_ANCHORS: {
                IO_POOL.execute(() -> {
                    try {
                        reply(id, STATUS_OK, 0, describeTrustAnchors());
                    } catch (Throwable t) {
                        Log.w(TAG, "trust anchors failed " + describeError(t));
                        reply(id, STATUS_IO_ERROR, 0, describeError(t));
                    }
                });
                break;
            }
            default:
                reply(id, STATUS_IO_ERROR, 0, "unknown TLS op kind " + kind);
                break;
        }
    }

    // ---- guest raw socket fd 原地升级 TLS ----
    // 宿主与 guest runtime 在同一 Android 进程内，guest PlainSocketImpl.fd
    // 就是本进程的真实 fd。dup 一份挂到宿主 SocketImpl（字段名由 Android
    // libcore 决定；反射失败则返回 null，doOpen 回落新开 TCP）。
    private static volatile java.lang.reflect.Field sSocketImplField;
    private static volatile java.lang.reflect.Field sImplFdField;
    private static volatile java.lang.reflect.Field sImplAddressField;
    private static volatile java.lang.reflect.Field sImplPortField;
    private static volatile java.lang.reflect.Field sImplLocalPortField;
    private static volatile java.lang.reflect.Field sFdDescriptorField;
    private static volatile boolean sAdoptProbed;

    private static java.lang.reflect.Field hostField(Class<?> type, String name) {
        for (Class<?> c = type; c != null && c != Object.class; c = c.getSuperclass()) {
            try {
                java.lang.reflect.Field f = c.getDeclaredField(name);
                f.setAccessible(true);
                return f;
            } catch (NoSuchFieldException ignored) {
            } catch (Throwable t) {
                return null;
            }
        }
        return null;
    }

    private static void probeAdoptFields() {
        if (sAdoptProbed) return;
        synchronized (TlsBridge.class) {
            if (sAdoptProbed) return;
            try {
                sSocketImplField = hostField(Socket.class, "impl");
                Class<?> implClass = java.net.SocketImpl.class;
                sImplFdField = hostField(implClass, "fd");
                sImplAddressField = hostField(implClass, "address");
                sImplPortField = hostField(implClass, "port");
                sImplLocalPortField = hostField(implClass, "localport");
                sFdDescriptorField = hostField(java.io.FileDescriptor.class, "descriptor");
            } catch (Throwable ignored) {
            }
            sAdoptProbed = true;
        }
    }

    /**
     * 宿主 Socket 子类：Android 15 的 connected/closed/address/port 等状态在
     * Socket 私有 hidden 字段里（反射被 hidden-api 过滤），但 fd 仍在
     * SocketImpl.fd（可反射设置）。这里覆盖公有状态/流方法，让 Conscrypt 的
     * SSLSocketFactory 接受这个已连接 fd 的原始 socket。
     */
    private static final class AdoptedSocket extends Socket {
        private final java.io.FileDescriptor fd;
        private final java.net.InetAddress address;
        private final int targetPort;
        private final java.net.InetAddress localAddress;
        private volatile boolean closed;
        private boolean inputShutdown;
        private boolean outputShutdown;
        private int soTimeout;
        private boolean tcpNoDelay = true;
        private boolean keepAlive;
        private java.io.InputStream in;
        private java.io.OutputStream out;

        AdoptedSocket(java.io.FileDescriptor fd, java.net.InetAddress address, int port) {
            super();
            this.fd = fd;
            this.address = address;
            this.targetPort = port;
            java.net.InetAddress local = null;
            try {
                java.net.SocketAddress sa = android.system.Os.getsockname(fd);
                if (sa instanceof java.net.InetSocketAddress) {
                    local = ((java.net.InetSocketAddress) sa).getAddress();
                }
            } catch (Throwable ignored) {
            }
            this.localAddress = local != null ? local : java.net.InetAddress.getLoopbackAddress();
        }

        @Override public boolean isConnected() { return !closed; }
        @Override public boolean isBound() { return true; }
        @Override public boolean isClosed() { return closed; }
        @Override public java.net.InetAddress getInetAddress() { return address; }
        @Override public int getPort() { return targetPort; }
        @Override public java.net.InetAddress getLocalAddress() { return localAddress; }
        @Override public int getLocalPort() { return 0; }

        @Override public synchronized java.io.InputStream getInputStream() throws java.io.IOException {
            if (closed) throw new java.net.SocketException("Socket is closed");
            if (in == null) {
                in = new java.io.FileInputStream(fd) {
                    @Override public void close() { AdoptedSocket.this.closeQuietly(); }
                };
            }
            return in;
        }

        @Override public synchronized java.io.OutputStream getOutputStream() throws java.io.IOException {
            if (closed) throw new java.net.SocketException("Socket is closed");
            if (out == null) {
                out = new java.io.FileOutputStream(fd) {
                    @Override public void close() { AdoptedSocket.this.closeQuietly(); }
                };
            }
            return out;
        }

        @Override public synchronized void close() {
            closeQuietly();
        }

        private void closeQuietly() {
            if (closed) return;
            closed = true;
            try {
                android.system.Os.close(fd);
            } catch (Throwable ignored) {
            }
        }

        @Override public synchronized void shutdownInput() throws java.io.IOException {
            if (closed || inputShutdown) return;
            try {
                android.system.Os.shutdown(fd, android.system.OsConstants.SHUT_RD);
                inputShutdown = true;
            } catch (android.system.ErrnoException e) {
                throw new java.net.SocketException("shutdownInput failed: " + e);
            }
        }

        @Override public synchronized void shutdownOutput() throws java.io.IOException {
            if (closed || outputShutdown) return;
            try {
                android.system.Os.shutdown(fd, android.system.OsConstants.SHUT_WR);
                outputShutdown = true;
            } catch (android.system.ErrnoException e) {
                throw new java.net.SocketException("shutdownOutput failed: " + e);
            }
        }

        @Override public boolean isInputShutdown() { return inputShutdown; }
        @Override public boolean isOutputShutdown() { return outputShutdown; }

        @Override public synchronized void setSoTimeout(int timeout) throws java.net.SocketException {
            if (timeout < 0) throw new java.net.SocketException("timeout < 0");
            soTimeout = timeout;
            if (closed) return;
            try {
                android.system.Os.setsockoptTimeval(fd, android.system.OsConstants.SOL_SOCKET,
                        android.system.OsConstants.SO_RCVTIMEO,
                        android.system.StructTimeval.fromMillis(timeout));
            } catch (android.system.ErrnoException e) {
                throw new java.net.SocketException("setSoTimeout failed: " + e);
            }
        }

        @Override public int getSoTimeout() { return soTimeout; }

        @Override public void setTcpNoDelay(boolean on) throws java.net.SocketException {
            setIntOption(android.system.OsConstants.IPPROTO_TCP,
                    android.system.OsConstants.TCP_NODELAY, on ? 1 : 0);
            tcpNoDelay = on;
        }

        @Override public boolean getTcpNoDelay() { return tcpNoDelay; }

        @Override public void setKeepAlive(boolean on) throws java.net.SocketException {
            setIntOption(android.system.OsConstants.SOL_SOCKET,
                    android.system.OsConstants.SO_KEEPALIVE, on ? 1 : 0);
            keepAlive = on;
        }

        @Override public boolean getKeepAlive() { return keepAlive; }

        private void setIntOption(int level, int option, int value) throws java.net.SocketException {
            if (closed) throw new java.net.SocketException("Socket is closed");
            try {
                android.system.Os.setsockoptInt(fd, level, option, value);
            } catch (android.system.ErrnoException e) {
                throw new java.net.SocketException("setsockopt failed: " + e);
            }
        }

    }

    private static String fdState(java.io.FileDescriptor fd) {
        try {
            int n = sFdDescriptorField.getInt(fd);
            String link = android.system.Os.readlink("/proc/self/fd/" + n);
            int lb = link.indexOf('['), rb = link.indexOf(']');
            if (lb < 0 || rb <= lb) return "inode=?";
            String inode = link.substring(lb + 1, rb);
            StringBuilder sb = new StringBuilder("inode=").append(inode);
            try {
                byte[] fi = java.nio.file.Files.readAllBytes(
                        java.nio.file.Paths.get("/proc/self/fdinfo/" + n));
                sb.append(" fdinfo=").append(new String(fi, java.nio.charset.StandardCharsets.UTF_8)
                        .replace("\n", " ").trim());
            } catch (Throwable t) {
                sb.append(" fdinfoerr=").append(t.getClass().getSimpleName());
            }
            try {
                sb.append(" mode=").append(Integer.toOctalString(android.system.Os.fstat(fd).st_mode));
            } catch (Throwable t) {
                sb.append(" modeerr=").append(t);
            }
            try {
                sb.append(" diag=").append(com.nestvm.host.NativeBridge.nativeSocketDiag(n));
            } catch (Throwable t) {
                sb.append(" diagerr=").append(t);
            }
            try {
                java.lang.reflect.Method m = android.system.Os.class.getDeclaredMethod(
                        "getsockoptInt", java.io.FileDescriptor.class, int.class, int.class);
                m.setAccessible(true);
                int soerr = (int) m.invoke(null, fd, 1, 4);
                sb.append(" soerr=").append(soerr);
            } catch (Throwable t) {
                sb.append(" soerrq=").append(t.getClass().getSimpleName());
            }
            for (String path : new String[]{"/proc/net/tcp6", "/proc/net/tcp"}) {
                try {
                    java.util.List<String> lines = java.nio.file.Files.readAllLines(java.nio.file.Paths.get(path));
                    for (String line : lines) {
                        String[] p = line.trim().split("\\s+");
                        if (p.length > 9 && p[9].equals(inode)) {
                            sb.append(" state=").append(p[3]).append(" txrx=").append(p[4]);
                            return sb.toString();
                        }
                    }
                    sb.append(" ").append(path.substring(10)).append(":").append(lines.size());
                } catch (Throwable t) {
                    sb.append(" err=").append(t.getClass().getSimpleName());
                }
            }
            return sb.toString();
        } catch (Throwable t) {
            return "stateerr=" + t;
        }
    }

    /** dup guest 已连接的 host fd 并包成宿主 java.net.Socket；失败返回 null。 */
    private static Socket adoptGuestFd(int guestFd, String host, int port) {
        probeAdoptFields();
        if (!(sSocketImplField != null && sImplFdField != null && sFdDescriptorField != null)) {
            return null;
        }
        java.io.FileDescriptor dupFd = null;
        try {
            java.io.FileDescriptor guestFdObj = new java.io.FileDescriptor();
            sFdDescriptorField.setInt(guestFdObj, guestFd);
            dupFd = android.system.Os.dup(guestFdObj);
            if (dupFd == null) return null;
            String peer = "";
            try { peer = " peer=" + android.system.Os.getpeername(dupFd) + " local=" + android.system.Os.getsockname(dupFd); } catch (Throwable pt) { peer = " sockerr=" + pt; }
            Log.i(TAG, "adopt fd guest=" + guestFd + " dup=" + sFdDescriptorField.getInt(dupFd) + " " + fdState(dupFd) + " host=" + host + ":" + port + peer);
            java.net.InetAddress address = null;
            try {
                address = java.net.InetAddress.getByName(host);
            } catch (Throwable ignored) {
            }
            Socket socket = new AdoptedSocket(dupFd, address, port);
            Object impl = sSocketImplField.get(socket);
            if (impl == null) {
                android.system.Os.close(dupFd);
                return null;
            }
            sImplFdField.set(impl, dupFd);
            if (sImplPortField != null) sImplPortField.setInt(impl, port);
            if (sImplLocalPortField != null) sImplLocalPortField.setInt(impl, 0);
            if (sImplAddressField != null && address != null) {
                try {
                    sImplAddressField.set(impl, address);
                } catch (Throwable ignored) {
                }
            }
            if (DEBUG_IO) {
                Log.d(TAG, "adopt rawfd ok host=" + host + ":" + port + " fd=" + guestFd);
            }
            return socket;
        } catch (Throwable t) {
            if (dupFd != null) {
                try {
                    android.system.Os.close(dupFd);
                } catch (Throwable ignored) {
                }
            }
            Log.w(TAG, "adopt rawfd failed host=" + host + " fd=" + guestFd + " " + describeError(t));
            return null;
        }
    }

    private static void doOpen(long id, String host, int port, int connectTimeoutMs,
            String alpnProtocols, int guestFd) {
        if (guestFd >= 0) {
            try {
                if (openAttempt(id, host, port, connectTimeoutMs, alpnProtocols, guestFd)) {
                    return;
                }
            } catch (Throwable t) {
                Log.w(TAG, "adopt path failed, fallback fresh tcp " + host + ":" + port + " "
                        + describeError(t));
            }
            if (openAttempt(id, host, port, connectTimeoutMs, alpnProtocols, -1)) return;
            reply(id, STATUS_IO_ERROR, 0, "open failed");
            return;
        }
        if (!openAttempt(id, host, port, connectTimeoutMs, alpnProtocols, -1)) {
            reply(id, STATUS_IO_ERROR, 0, "open failed");
        }
    }

    /** 尝试建立一条 TLS 连接；成功时回复 OK 并返回 true。guestFd>=0 时优先复用。 */
    private static boolean openAttempt(long id, String host, int port, int connectTimeoutMs,
            String alpnProtocols, int guestFd) {
        SSLSocket socket = null;
        Socket raw = null;
        try {
            SSLSocketFactory factory = (SSLSocketFactory) SSLSocketFactory.getDefault();
            int timeout = connectTimeoutMs > 0 ? connectTimeoutMs : 15000;
            if (guestFd >= 0) {
                raw = adoptGuestFd(guestFd, host, port);
            }
            if (raw == null) {
                raw = new Socket();
                raw.connect(new InetSocketAddress(host, port), timeout);
            }
            socket = (SSLSocket) factory.createSocket(raw, host, port, true);
            SSLParameters parameters = socket.getSSLParameters();
            parameters.setEndpointIdentificationAlgorithm("HTTPS");
            String[] requestedAlpn = parseAlpnProtocols(alpnProtocols);
            java.util.ArrayList<String> alpnList = new java.util.ArrayList<>();
            for (String p : requestedAlpn) {
                if ("h2".equals(p) || "h2c".equals(p)) continue;
                alpnList.add(p);
            }
            if (!alpnList.isEmpty() && alpnList.size() != requestedAlpn.length) {
                Log.i(TAG, "alpn downgrade h2 -> " + alpnList + " for " + host);
            }
            if (requestedAlpn.length > 0 && alpnList.isEmpty()) {
                alpnList.add("http/1.1");
            }
            String[] alpn = alpnList.toArray(new String[0]);
            if (alpn.length > 0) {
                parameters.setApplicationProtocols(alpn);
            }
            socket.setSSLParameters(parameters);
            // TLS 握手同样必须受连接超时约束：服务端只接收 TCP 不完成握手时
            // 无限阻塞会占死调用线程，导致后续请求排队超时。
            socket.setSoTimeout(timeout);
            try {
                socket.startHandshake();
            } finally {
                try {
                    socket.setSoTimeout(0);
                } catch (Throwable ignored) {
                }
            }
            long handle = NEXT_HANDLE.incrementAndGet();
            Conn conn = new Conn(handle, socket, host);
            CONNS.put(handle, conn);
            reply(id, STATUS_OK, handle, describeSession(conn));
            return true;
        } catch (Throwable t) {
            String resolved = "?";
            try {
                if (raw != null && raw.getInetAddress() != null) {
                    resolved = raw.getInetAddress().getHostAddress();
                }
            } catch (Throwable ignored) {
            }
            if (DEBUG_OPEN_FAIL_STACK.compareAndSet(false, true)) {
                Log.w(TAG, "open failed " + host + ":" + port + " addr=" + resolved + " "
                        + describeError(t));
                Log.e(TAG, "open failed stack", t);
            }
            closeQuietly(socket);
            if (socket == null) closeQuietly(raw);
            if (guestFd >= 0) throw new RuntimeException(describeError(t), t);
            reply(id, statusFor(t), 0, describeError(t));
            return false;
        }
    }

    /** 宿主系统信任锚（X509TrustManager.getAcceptedIssuers）-> guest 证书投影。 */
    private static String describeTrustAnchors() {
        StringBuilder out = new StringBuilder();
        X509Certificate[] issuers = null;
        try {
            javax.net.ssl.TrustManagerFactory tmf =
                    javax.net.ssl.TrustManagerFactory.getInstance(
                            javax.net.ssl.TrustManagerFactory.getDefaultAlgorithm());
            tmf.init((java.security.KeyStore) null);
            for (javax.net.ssl.TrustManager tm : tmf.getTrustManagers()) {
                if (tm instanceof javax.net.ssl.X509TrustManager) {
                    issuers = ((javax.net.ssl.X509TrustManager) tm).getAcceptedIssuers();
                    break;
                }
            }
        } catch (Throwable t) {
            Log.w(TAG, "load host trust anchors failed " + describeError(t));
        }
        if (issuers == null) return out.toString();
        int index = 0;
        for (X509Certificate cert : issuers) {
            if (cert == null) continue;
            appendCertificateRecord(out, cert, index++);
        }
        return out.toString();
    }

    /** 单张 X509 证书 -> cert=/cert_san= 行（与 guest BridgedCertificateCodec 对齐）。 */
    private static void appendCertificateRecord(StringBuilder out, X509Certificate cert,
            int index) {
        try {
            String subject = x500Name(cert, true);
            String issuer = x500Name(cert, false);
            String sigAlgName = "";
            String sigAlgOid = "";
            try { sigAlgName = String.valueOf(cert.getSigAlgName()); } catch (Throwable ignored) {}
            try { sigAlgOid = String.valueOf(cert.getSigAlgOID()); } catch (Throwable ignored) {}
            long notBefore = 0L;
            long notAfter = 0L;
            try { notBefore = cert.getNotBefore().getTime(); } catch (Throwable ignored) {}
            try { notAfter = cert.getNotAfter().getTime(); } catch (Throwable ignored) {}
            String serialHex = "";
            try { serialHex = cert.getSerialNumber().toString(16); } catch (Throwable ignored) {}
            String keyAlg = "";
            String spkiHex = "";
            try {
                PublicKey key = cert.getPublicKey();
                if (key != null) {
                    keyAlg = String.valueOf(key.getAlgorithm());
                    byte[] encoded = key.getEncoded();
                    if (encoded != null) spkiHex = hex(encoded);
                }
            } catch (Throwable ignored) {}
            int keyUsageBits = 0;
            try {
                boolean[] ku = cert.getKeyUsage();
                if (ku != null) {
                    for (int b = 0; b < ku.length && b < 16; b++) {
                        if (ku[b]) keyUsageBits |= (1 << b);
                    }
                }
            } catch (Throwable ignored) {}
            int basicConstraints = -1;
            try { basicConstraints = cert.getBasicConstraints(); } catch (Throwable ignored) {}
            String derB64 = "";
            try {
                byte[] encoded = cert.getEncoded();
                if (encoded != null) {
                    derB64 = Base64.encodeToString(encoded, Base64.NO_WRAP);
                }
            } catch (Throwable ignored) {}
            appendLine(out, "cert", index + "|" + b64(subject) + "|" + b64(issuer)
                    + "|" + b64(sigAlgName) + "|" + b64(sigAlgOid) + "|" + serialHex
                    + "|" + notBefore + "|" + notAfter + "|" + b64(keyAlg)
                    + "|" + spkiHex + "|" + keyUsageBits + "|" + basicConstraints
                    + "|" + derB64);
            try {
                Collection<List<?>> certSans = cert.getSubjectAlternativeNames();
                if (certSans != null) {
                    for (List<?> entry : certSans) {
                        if (entry == null || entry.size() < 2) continue;
                        Object type = entry.get(0);
                        Object value = entry.get(1);
                        if (type instanceof Integer && value != null) {
                            appendLine(out, "cert_san",
                                    index + "|" + ((Integer) type).intValue()
                                            + "|" + b64(String.valueOf(value)));
                        }
                    }
                }
            } catch (Throwable ignored) {
            }
        } catch (Throwable ignored) {
        }
    }

    /** 宿主握手结果 -> guest 会话/证书身份投影（行编码）。 */
    private static String[] parseAlpnProtocols(String csv) {
        if (csv == null || csv.isEmpty()) return new String[0];
        String[] raw = csv.split(",");
        java.util.ArrayList<String> out = new java.util.ArrayList<>();
        for (String item : raw) {
            if (item == null) continue;
            String p = item.trim();
            if (p.isEmpty() || p.getBytes(StandardCharsets.US_ASCII).length > 255) continue;
            if (!out.contains(p)) out.add(p);
        }
        return out.toArray(new String[0]);
    }

    private static String describeSession(Conn conn) {
        StringBuilder out = new StringBuilder();
        SSLSession session = conn.session;
        appendLine(out, "protocol", session.getProtocol());
        appendLine(out, "cipher", session.getCipherSuite());
        try {
            String alpn = conn.socket.getApplicationProtocol();
            if (alpn != null && !alpn.isEmpty()) appendLine(out, "alpn", alpn);
        } catch (Throwable ignored) {
        }
        try {
            if (conn.socket.getInetAddress() != null) {
                appendLine(out, "addr", conn.socket.getInetAddress().getHostAddress());
            }
        } catch (Throwable ignored) {
        }
        try {
            Certificate[] chain = session.getPeerCertificates();
            if (chain != null && chain.length > 0 && chain[0] instanceof X509Certificate) {
                X509Certificate leaf = (X509Certificate) chain[0];
                try {
                    appendLine(out, "subject", leaf.getSubjectX500Principal().getName());
                } catch (Throwable ignored) {
                }
                try {
                    appendLine(out, "issuer", leaf.getIssuerX500Principal().getName());
                } catch (Throwable ignored) {
                }
                try {
                    Collection<List<?>> sans = leaf.getSubjectAlternativeNames();
                    if (sans != null) {
                        for (List<?> entry : sans) {
                            if (entry == null || entry.size() < 2) continue;
                            Object type = entry.get(0);
                            Object value = entry.get(1);
                            if (type instanceof Integer && value instanceof String) {
                                appendLine(out, "san",
                                        ((Integer) type).intValue() + "|" + value);
                            }
                        }
                    }
                } catch (Throwable ignored) {
                }
                try {
                    PublicKey key = leaf.getPublicKey();
                    if (key != null && key.getEncoded() != null) {
                        appendLine(out, "spki",
                                key.getAlgorithm() + "|" + hex(key.getEncoded()));
                    }
                } catch (Throwable ignored) {
                }
            }
            // 完整对端证书链投影（AOSP SSLSession.getPeerCertificates 语义）：
            // 真实 TLS 对端返回 leaf + 中间证书 + root。仅给 leaf 会让依赖
            // 完整链的 guest 校验器（证书固定/链构造）判定不受信。
            if (chain != null) {
                for (int i = 0; i < chain.length; i++) {
                    if (!(chain[i] instanceof X509Certificate)) continue;
                    X509Certificate cert = (X509Certificate) chain[i];
                    String subject = x500Name(cert, true);
                    String issuer = x500Name(cert, false);
                    String sigAlgName = "";
                    String sigAlgOid = "";
                    try { sigAlgName = String.valueOf(cert.getSigAlgName()); } catch (Throwable ignored) {}
                    try { sigAlgOid = String.valueOf(cert.getSigAlgOID()); } catch (Throwable ignored) {}
                    long notBefore = 0L;
                    long notAfter = 0L;
                    try { notBefore = cert.getNotBefore().getTime(); } catch (Throwable ignored) {}
                    try { notAfter = cert.getNotAfter().getTime(); } catch (Throwable ignored) {}
                    String serialHex = "";
                    try { serialHex = cert.getSerialNumber().toString(16); } catch (Throwable ignored) {}
                    String keyAlg = "";
                    String spkiHex = "";
                    try {
                        PublicKey key = cert.getPublicKey();
                        if (key != null) {
                            keyAlg = String.valueOf(key.getAlgorithm());
                            byte[] encoded = key.getEncoded();
                            if (encoded != null) spkiHex = hex(encoded);
                        }
                    } catch (Throwable ignored) {}
                    int keyUsageBits = 0;
                    try {
                        boolean[] ku = cert.getKeyUsage();
                        if (ku != null) {
                            for (int b = 0; b < ku.length && b < 16; b++) {
                                if (ku[b]) keyUsageBits |= (1 << b);
                            }
                        }
                    } catch (Throwable ignored) {}
                    int basicConstraints = -1;
                    try { basicConstraints = cert.getBasicConstraints(); } catch (Throwable ignored) {}
                    String derB64 = "";
                    try {
                        byte[] encoded = cert.getEncoded();
                        if (encoded != null) {
                            derB64 = Base64.encodeToString(encoded, Base64.NO_WRAP);
                        }
                    } catch (Throwable ignored) {}
                    appendLine(out, "cert", i + "|" + b64(subject) + "|" + b64(issuer)
                            + "|" + b64(sigAlgName) + "|" + b64(sigAlgOid) + "|" + serialHex
                            + "|" + notBefore + "|" + notAfter + "|" + b64(keyAlg)
                            + "|" + spkiHex + "|" + keyUsageBits + "|" + basicConstraints
                            + "|" + derB64);
                    try {
                        Collection<List<?>> certSans = cert.getSubjectAlternativeNames();
                        if (certSans != null) {
                            for (List<?> entry : certSans) {
                                if (entry == null || entry.size() < 2) continue;
                                Object type = entry.get(0);
                                Object value = entry.get(1);
                                if (type instanceof Integer && value != null) {
                                    appendLine(out, "cert_san",
                                            i + "|" + ((Integer) type).intValue()
                                                    + "|" + b64(String.valueOf(value)));
                                }
                            }
                        }
                    } catch (Throwable ignored) {
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return out.toString();
    }

    private static String x500Name(X509Certificate cert, boolean subject) {
        try {
            return subject ? cert.getSubjectX500Principal().getName()
                    : cert.getIssuerX500Principal().getName();
        } catch (Throwable ignored) {
        }
        try {
            java.security.Principal p = subject ? cert.getSubjectDN() : cert.getIssuerDN();
            return p == null ? "" : String.valueOf(p.getName());
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static String b64(String value) {
        if (value == null) return "";
        return Base64.encodeToString(value.getBytes(StandardCharsets.UTF_8),
                Base64.NO_WRAP);
    }

    private static void appendLine(StringBuilder out, String key, String value) {
        if (value == null) return;
        // 行协议：值内不得含换行（DN/SAN 不会出现；防御性替换）。
        String clean = value.replace('\n', ' ').replace('\r', ' ');
        out.append(key).append('=').append(clean).append('\n');
    }

    private static String hex(byte[] bytes) {
        char[] digits = "0123456789abcdef".toCharArray();
        char[] out = new char[bytes.length * 2];
        for (int i = 0; i < bytes.length; i++) {
            int v = bytes[i] & 0xFF;
            out[i * 2] = digits[v >>> 4];
            out[i * 2 + 1] = digits[v & 0xF];
        }
        return new String(out);
    }

    private static int statusFor(Throwable t) {
        Throwable root = t;
        int depth = 0;
        while (root.getCause() != null && root.getCause() != root && depth++ < 4) {
            root = root.getCause();
        }
        if (t instanceof SocketTimeoutException || root instanceof SocketTimeoutException) {
            return STATUS_TIMEOUT;
        }
        if (t instanceof SSLException || root instanceof SSLException) {
            return STATUS_SSL_ERROR;
        }
        if (t instanceof ConnectException || root instanceof ConnectException) {
            return STATUS_CONNECT_ERROR;
        }
        if (t instanceof SocketException || root instanceof SocketException) {
            String message = String.valueOf(t.getMessage());
            if (message.toLowerCase(Locale.ROOT).contains("closed")) return STATUS_CLOSED;
            return STATUS_IO_ERROR;
        }
        return STATUS_IO_ERROR;
    }

    private static String describeError(Throwable t) {
        String message = t.getClass().getName();
        String detail = t.getMessage();
        if (detail != null) message += ": " + detail;
        if (message.length() > 4000) message = message.substring(0, 4000);
        return message;
    }

    private static void reply(long id, int status, long handle, String text) {
        reply(id, status, handle, text == null ? null : text.getBytes(StandardCharsets.UTF_8));
    }

    private static void reply(long id, int status, long handle, byte[] data) {
        try {
            NativeBridge.nativeTlsReply(id, status, handle, data);
        } catch (Throwable t) {
            Log.e(TAG, "nativeTlsReply failed id=" + id, t);
        }
    }

    private static void closeQuietly(SSLSocket socket) {
        if (socket == null) return;
        try {
            socket.close();
        } catch (Throwable ignored) {
        }
    }

    private static void closeQuietly(Socket socket) {
        if (socket == null) return;
        try {
            socket.close();
        } catch (Throwable ignored) {
        }
    }

    private static final class Conn {
        final long handle;
        final SSLSocket socket;
        final String host;
        volatile long lastActivityNanos = System.nanoTime();
        final InputStream input;
        final OutputStream output;
        final SSLSession session;

        Conn(long handle, SSLSocket socket, String host) throws IOException {
            this.handle = handle;
            this.socket = socket;
            this.host = host;
            this.input = socket.getInputStream();
            this.output = socket.getOutputStream();
            this.session = socket.getSession();
        }

        synchronized void write(byte[] data, int offset, int length) throws IOException {
            if (DEBUG_IO && data != null && length > 0) {
                if (host != null && host.contains("render-prod") && length > 0) {
                    try {
                        boolean on = false;
                        // lightweight prop check via android.os.SystemProperties is hidden; use reflection
                        Class<?> sp = Class.forName("android.os.SystemProperties");
                        java.lang.reflect.Method m = sp.getMethod("get", String.class, String.class);
                        on = "1".equals(m.invoke(null, "debug.nestvm.tlsdump", "0"));
                        if (on) {
                            if (TlsBridge.DBG_REQ_N.getAndIncrement() < 2) {
                                String all = new String(data, offset, Math.min(length, 1200), StandardCharsets.ISO_8859_1);
                                Log.d(TAG, "REQHDR h=" + handle + " " + all.replace("\r", "|").replace("\n", "|"));
                            }
                        }
                    } catch (Throwable ignored) {}
                }
            }
            if (DEBUG_IO && data != null && length > 0) {
                int n = Math.min(length, 512);
                String head = new String(data, offset, n, StandardCharsets.ISO_8859_1);
                int nl = head.indexOf('\n');
                Log.d(TAG, "REQ h=" + handle + " " + host + " len=" + length + " " + (nl > 0 ? head.substring(0, nl) : head).trim());
                if (length <= 64) {
                    StringBuilder hx = new StringBuilder();
                    for (int i = 0; i < length; i++) hx.append(String.format("%02x", data[offset + i] & 0xff));
                    Log.d(TAG, "REQHEX h=" + handle + " " + hx);
                }
            }
            output.write(data, offset, length);
            output.flush();
            lastActivityNanos = System.nanoTime();
        }

        /** 读取到调用方提供的复用缓冲；返回读取字节数，-1 = EOF。 */
        int readInto(byte[] buffer, int maxBytes, int soTimeoutMs) throws IOException {
            socket.setSoTimeout(soTimeoutMs <= 0 ? 0 : soTimeoutMs);
            lastActivityNanos = System.nanoTime();
            int size = Math.max(1, Math.min(maxBytes, MAX_REPLY_BYTES));
            int n = input.read(buffer, 0, size);
            if (n < 0) return -1;
            if (n == 0) return 0;
            // 合并宿主 TLS 栈已解出的相邻小片（HTTP chunk 头/CRLF 与同一批到达
            // 的数据），减少一次 guest-native 往返与跨线程唤醒。
            for (int guard = 0; guard < 8 && n < size; guard++) {
                int avail;
                try {
                    avail = input.available();
                } catch (Throwable t) {
                    break;
                }
                if (avail <= 0) break;
                int cap = Math.min(size - n, avail);
                if (cap <= 0) break;
                int prevTimeout = socket.getSoTimeout();
                try {
                    socket.setSoTimeout(1);
                    int more = input.read(buffer, n, cap);
                    if (more <= 0) break;
                    n += more;
                } catch (java.net.SocketTimeoutException e) {
                    break;
                } finally {
                    try { socket.setSoTimeout(prevTimeout); } catch (Throwable ignored) {}
                }
            }
            if (DEBUG_IO && n >= 5 && buffer[0] == 'H' && buffer[1] == 'T' && buffer[2] == 'T' && buffer[3] == 'P') {
                int lim = Math.min(n, 512);
                String head = new String(buffer, 0, lim, StandardCharsets.ISO_8859_1);
                int nl = head.indexOf('\n');
                Log.d(TAG, "RSP h=" + handle + " " + host + " " + (nl > 0 ? head.substring(0, nl) : head).trim());
            } else if (DEBUG_IO) {
                String preview = "";
                if (n <= 512) {
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < n; i++) {
                        int c = buffer[i] & 0xff;
                        sb.append(c >= 0x20 && c < 0x7f ? (char) c : (c == '\n' ? '|' : '.'));
                    }
                    preview = " body=" + sb;
                }
                Log.d(TAG, "RSPB h=" + handle + " " + host + " n=" + n
                        + " b0=" + (buffer[0] & 0xff) + " b1=" + (n > 1 ? (buffer[1] & 0xff) : 0)
                        + " b2=" + (n > 2 ? (buffer[2] & 0xff) : 0) + " b3=" + (n > 3 ? (buffer[3] & 0xff) : 0)
                        + preview);
            }
            return n;
        }

        void closeQuietly() {
            try {
                socket.close();
            } catch (Throwable ignored) {
            }
        }
    }
}
