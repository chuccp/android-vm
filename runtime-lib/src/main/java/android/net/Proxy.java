package android.net;

/**
 * Guest 侧 android.net.Proxy（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Proxy {

    public static final java.lang.String PROXY_CHANGE_ACTION = "android.intent.action.PROXY_CHANGE";

    public Proxy() {
    }

    public static java.lang.String getHost(android.content.Context a0) {
        return null;
    }

    public static int getPort(android.content.Context a0) {
        return 0;
    }

    public static java.lang.String getDefaultHost() {
        return null;
    }

    public static int getDefaultPort() {
        return 0;
    }
}
