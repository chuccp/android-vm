package android.webkit;

/**
 * Guest 侧 android.webkit.GeolocationPermissions（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class GeolocationPermissions {

    public GeolocationPermissions() {
    }

    public static android.webkit.GeolocationPermissions getInstance() {
        return null;
    }

    public void getOrigins(android.webkit.ValueCallback a0) {
    }

    public void getAllowed(java.lang.String a0, android.webkit.ValueCallback a1) {
    }

    public void clear(java.lang.String a0) {
    }

    public void allow(java.lang.String a0) {
    }

    public void clearAll() {
    }

    public interface Callback {

        default void invoke(java.lang.String a0, boolean a1, boolean a2) {
        }
    }
}
