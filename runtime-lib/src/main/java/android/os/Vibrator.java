package android.os;

/**
 * Guest 侧 android.os.Vibrator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Vibrator {

    public static final int VIBRATION_EFFECT_SUPPORT_NO = 2;
    public static final int VIBRATION_EFFECT_SUPPORT_UNKNOWN = 0;
    public static final int VIBRATION_EFFECT_SUPPORT_YES = 1;

    public Vibrator() {
    }

    public int getId() {
        return 0;
    }

    public boolean hasVibrator() {
        return false;
    }

    public boolean hasAmplitudeControl() {
        return false;
    }

    public float getResonantFrequency() {
        return 0.0f;
    }

    public float getQFactor() {
        return 0.0f;
    }

    public void vibrate(long a0) {
    }

    public void vibrate(long a0, android.media.AudioAttributes a1) {
    }

    public void vibrate(long[] a0, int a1) {
    }

    public void vibrate(long[] a0, int a1, android.media.AudioAttributes a2) {
    }

    public void vibrate(android.os.VibrationEffect a0) {
    }

    public void vibrate(android.os.VibrationEffect a0, android.media.AudioAttributes a1) {
    }

    public void vibrate(android.os.VibrationEffect a0, android.os.VibrationAttributes a1) {
    }

    public int[] areEffectsSupported(int[] a0) {
        return null;
    }

    public int areAllEffectsSupported(int[] a0) {
        return 0;
    }

    public boolean[] arePrimitivesSupported(int[] a0) {
        return null;
    }

    public boolean areAllPrimitivesSupported(int[] a0) {
        return false;
    }

    public int[] getPrimitiveDurations(int[] a0) {
        return null;
    }

    public void cancel() {
    }
}
