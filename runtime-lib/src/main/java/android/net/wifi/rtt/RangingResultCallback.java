package android.net.wifi.rtt;

/**
 * Guest 侧 android.net.wifi.rtt.RangingResultCallback（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RangingResultCallback {

    public static final int STATUS_CODE_FAIL = 1;
    public static final int STATUS_CODE_FAIL_RTT_NOT_AVAILABLE = 2;

    public RangingResultCallback() {
    }

    public void onRangingFailure(int a0) {
    }

    public void onRangingResults(java.util.List a0) {
    }
}
