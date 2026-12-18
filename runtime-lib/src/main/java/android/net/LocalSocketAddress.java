package android.net;

/**
 * Guest 侧 android.net.LocalSocketAddress（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LocalSocketAddress {

    public LocalSocketAddress() {
    }

    public LocalSocketAddress(java.lang.String a0, android.net.LocalSocketAddress.Namespace a1) {
    }

    public LocalSocketAddress(java.lang.String a0) {
    }

    public java.lang.String getName() {
        return null;
    }

    public android.net.LocalSocketAddress.Namespace getNamespace() {
        return null;
    }

    public enum Namespace {

        ABSTRACT, RESERVED, FILESYSTEM;


    }
}
