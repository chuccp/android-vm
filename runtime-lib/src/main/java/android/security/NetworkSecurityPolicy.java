package android.security;

/**
 * Guest 侧 android.security.NetworkSecurityPolicy（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class NetworkSecurityPolicy {

    public NetworkSecurityPolicy() {
    }

    public static android.security.NetworkSecurityPolicy getInstance() {
        return null;
    }

    public boolean isCleartextTrafficPermitted() {
        return false;
    }

    public boolean isCleartextTrafficPermitted(java.lang.String a0) {
        return false;
    }
}
