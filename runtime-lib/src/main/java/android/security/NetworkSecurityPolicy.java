package android.security;

/**
 * Guest 侧 android.security.NetworkSecurityPolicy（AOSP 公开面补齐）。
 *
 * <p>Android 上 getInstance() 永不返回 null，OkHttp 会反射调用 getInstance()
 * 再在实例上调用 isCleartextTrafficPermitted(host)。这里返回进程级单例；
 * VM 网络桥不强制拦截明文流量，因此默认允许明文（等价于 manifest 声明
 * usesCleartextTraffic=true / 旧 targetSdk 的默认行为）。
 */
public class NetworkSecurityPolicy {

    private static final NetworkSecurityPolicy INSTANCE = new NetworkSecurityPolicy();

    public NetworkSecurityPolicy() {
    }

    public static android.security.NetworkSecurityPolicy getInstance() {
        return INSTANCE;
    }

    public boolean isCleartextTrafficPermitted() {
        return true;
    }

    public boolean isCleartextTrafficPermitted(java.lang.String a0) {
        return true;
    }
}
