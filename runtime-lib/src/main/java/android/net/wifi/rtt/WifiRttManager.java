package android.net.wifi.rtt;

/**
 * Guest 侧 android.net.wifi.rtt.WifiRttManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiRttManager {

    public static final java.lang.String ACTION_WIFI_RTT_STATE_CHANGED = "android.net.wifi.rtt.action.WIFI_RTT_STATE_CHANGED";
    public static final java.lang.String CHARACTERISTICS_KEY_BOOLEAN_LCI = "key_lci";
    public static final java.lang.String CHARACTERISTICS_KEY_BOOLEAN_LCR = "key_lcr";
    public static final java.lang.String CHARACTERISTICS_KEY_BOOLEAN_NTB_INITIATOR = "key_ntb_initiator";
    public static final java.lang.String CHARACTERISTICS_KEY_BOOLEAN_ONE_SIDED_RTT = "key_one_sided_rtt";
    public static final java.lang.String CHARACTERISTICS_KEY_BOOLEAN_STA_RESPONDER = "key_sta_responder";

    public WifiRttManager() {
    }

    public boolean isAvailable() {
        return false;
    }

    public void startRanging(android.net.wifi.rtt.RangingRequest a0, java.util.concurrent.Executor a1, android.net.wifi.rtt.RangingResultCallback a2) {
    }

    public android.os.Bundle getRttCharacteristics() {
        return null;
    }
}
