package android.net;

/**
 * Guest 侧 android.net.DnsResolver（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class DnsResolver {

    public static final int CLASS_IN = 1;
    public static final int ERROR_PARSE = 0;
    public static final int ERROR_SYSTEM = 1;
    public static final int FLAG_EMPTY = 0;
    public static final int FLAG_NO_CACHE_LOOKUP = 4;
    public static final int FLAG_NO_CACHE_STORE = 2;
    public static final int FLAG_NO_RETRY = 1;
    public static final int TYPE_A = 1;
    public static final int TYPE_AAAA = 28;

    public DnsResolver() {
    }

    public static android.net.DnsResolver getInstance() {
        return null;
    }

    public void rawQuery(android.net.Network a0, byte[] a1, int a2, java.util.concurrent.Executor a3, android.os.CancellationSignal a4, android.net.DnsResolver.Callback a5) {
    }

    public void rawQuery(android.net.Network a0, java.lang.String a1, int a2, int a3, int a4, java.util.concurrent.Executor a5, android.os.CancellationSignal a6, android.net.DnsResolver.Callback a7) {
    }

    public void query(android.net.Network a0, java.lang.String a1, int a2, java.util.concurrent.Executor a3, android.os.CancellationSignal a4, android.net.DnsResolver.Callback a5) {
    }

    public void query(android.net.Network a0, java.lang.String a1, int a2, int a3, java.util.concurrent.Executor a4, android.os.CancellationSignal a5, android.net.DnsResolver.Callback a6) {
    }

    public interface Callback<T> {

        default void onAnswer(java.lang.Object a0, int a1) {
        }

        default void onError(android.net.DnsResolver.DnsException a0) {
        }
    }

    public class DnsException extends java.lang.Exception {

        public int code = 0;

        public DnsException() {
        }

        public DnsException(int a0, java.lang.Throwable a1) {
        }
    }
}
