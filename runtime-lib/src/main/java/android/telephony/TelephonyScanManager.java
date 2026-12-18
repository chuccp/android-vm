package android.telephony;

/**
 * Guest 侧 android.telephony.TelephonyScanManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class TelephonyScanManager {

    public TelephonyScanManager() {
    }

    public class NetworkScanCallback {

        public NetworkScanCallback() {
        }

        public void onResults(java.util.List a0) {
        }

        public void onComplete() {
        }

        public void onError(int a0) {
        }
    }
}
