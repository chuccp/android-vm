package javax.net.ssl;

/**
 * 宿主 TLS 桥接接缝（VM intrinsic：libnestvm.so 的 BindWellKnownNatives 绑定，
 * 实现见 app/src/main/cpp/core/tls_bridge.cc）。
 *
 * 语义口径（bridge-first）：TLS 握手/证书链/主机名校验/SNI/协议/cipher 全部由
 * 宿主真 TLS 栈完成；本类只传递字节流与连接生命周期。所有阻塞都经 VM 调度器
 * 协作切片等待，不占用 carrier。
 *
 * open 返回文本元数据（首行 {@code handle=<id>}，其余 key=value）：
 * protocol/cipher/alpn/subject/issuer/san=type|value/spki=alg|hex/addr=ip。
 */
final class VmTls {
    private VmTls() {
    }

    /** 建立宿主 TLS 连接；返回元数据串（connectTimeoutMs &lt;= 0 = 宿主默认）。 */
    static native String open(String host, int port, int connectTimeoutMs, String alpnProtocols);

    /** 复用 guest 已连接的明文 socket host fd（宿主 dup 后原地 TLS，避免二次建连）。 */
    static native String openWithFd(String host, int port, int connectTimeoutMs,
            String alpnProtocols, int rawFd);

    /** 写入 data[off, off+len)；IO 异常经 native 上抛。 */
    static native void write(long handle, byte[] data, int off, int len)
            throws java.io.IOException;

    /** 读取至多 maxBytes；返回 null = EOF；SO_TIMEOUT 到期抛 SocketTimeoutException。 */
    static native byte[] read(long handle, int soTimeoutMs, int maxBytes)
            throws java.io.IOException;

    /** 关闭宿主连接（释放宿主 SSLSocket）。 */
    static native void close(long handle);

    /** 宿主系统信任锚投影（cert=/cert_san= 行编码，X509TrustManager.acceptedIssuers 语义）。 */
    static native String trustAnchors();
}
