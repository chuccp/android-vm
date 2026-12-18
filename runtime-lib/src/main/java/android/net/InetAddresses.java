package android.net;

/**
 * Guest 侧 android.net.InetAddresses（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class InetAddresses {

    public InetAddresses() {
    }

    public static boolean isNumericAddress(java.lang.String a0) {
        return false;
    }

    public static java.net.InetAddress parseNumericAddress(java.lang.String a0) {
        return null;
    }
}
