package android.telephony;

/**
 * AOSP android.telephony.SignalStrength：信号强度的公开面。
 *
 * <p>本 VM 无基带，{@link TelephonyManager#getSignalStrength()} 返回 null；本类只
 * 提供 AOSP 的公开签名与常量，供监听器/描述符解析使用，不伪造信号数值
 * （{@link #getLevel()} 对应 AOSP 的 SIGNAL_STRENGTH_NONE_OR_UNKNOWN = 0）。
 */
public class SignalStrength {

    public static final int SIGNAL_STRENGTH_NONE_OR_UNKNOWN = 0;
    public static final int SIGNAL_STRENGTH_POOR = 1;
    public static final int SIGNAL_STRENGTH_MODERATE = 2;
    public static final int SIGNAL_STRENGTH_GOOD = 3;
    public static final int SIGNAL_STRENGTH_GREAT = 4;

    /** AOSP 同形：0..4 的信号等级。 */
    public int getLevel() {
        return SIGNAL_STRENGTH_NONE_OR_UNKNOWN;
    }

    public boolean isGsm() {
        return true;
    }

    @Override
    public String toString() {
        return "SignalStrength{level=" + getLevel() + "}";
    }
}
