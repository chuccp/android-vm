package android.net;

/**
 * Guest 侧 android.net.LocalServerSocket（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LocalServerSocket implements java.io.Closeable {

    public LocalServerSocket() {
    }

    public LocalServerSocket(java.lang.String a0) {
    }

    public LocalServerSocket(java.io.FileDescriptor a0) {
    }

    public android.net.LocalSocketAddress getLocalSocketAddress() {
        return null;
    }

    public android.net.LocalSocket accept() {
        return null;
    }

    public java.io.FileDescriptor getFileDescriptor() {
        return null;
    }

    public void close() {
    }
}
