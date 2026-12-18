package android.location;

/**
 * Guest 侧 android.location.OnNmeaMessageListener（AOSP 公开面）。
 */
public interface OnNmeaMessageListener {

    void onNmeaMessage(String message, long timestamp);
}
