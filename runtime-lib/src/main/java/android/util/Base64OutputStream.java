package android.util;

/**
 * Guest 侧 android.util.Base64OutputStream（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Base64OutputStream extends java.io.FilterOutputStream {

    public Base64OutputStream(java.io.OutputStream a0, int a1) {
        super(a0);
    }

    public void write(int a0) {
    }

    public void write(byte[] a0, int a1, int a2) {
    }

    public void close() {
    }
}
