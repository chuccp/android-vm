package android.util;

/**
 * Guest 侧 android.util.Base64InputStream（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Base64InputStream extends java.io.FilterInputStream {

    public Base64InputStream(java.io.InputStream a0, int a1) {
        super(a0);
    }

    public boolean markSupported() {
        return false;
    }

    public void mark(int a0) {
    }

    public void reset() {
    }

    public void close() {
    }

    public int available() {
        return 0;
    }

    public long skip(long a0) {
        return 0L;
    }

    public int read() {
        return 0;
    }

    public int read(byte[] a0, int a1, int a2) {
        return 0;
    }
}
