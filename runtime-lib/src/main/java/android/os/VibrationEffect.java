package android.os;

/**
 * Guest 侧 android.os.VibrationEffect（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class VibrationEffect implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int DEFAULT_AMPLITUDE = -1;
    public static final int EFFECT_CLICK = 0;
    public static final int EFFECT_DOUBLE_CLICK = 1;
    public static final int EFFECT_HEAVY_CLICK = 5;
    public static final int EFFECT_TICK = 2;

    public VibrationEffect() {
    }

    public static android.os.VibrationEffect createOneShot(long a0, int a1) {
        return null;
    }

    public static android.os.VibrationEffect createWaveform(long[] a0, int a1) {
        return null;
    }

    public static android.os.VibrationEffect createWaveform(long[] a0, int[] a1, int a2) {
        return null;
    }

    public static android.os.VibrationEffect createPredefined(int a0) {
        return null;
    }

    public static android.os.VibrationEffect.Composition startComposition() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public final class Composition {

        public static final int PRIMITIVE_CLICK = 1;
        public static final int PRIMITIVE_LOW_TICK = 8;
        public static final int PRIMITIVE_QUICK_FALL = 6;
        public static final int PRIMITIVE_QUICK_RISE = 4;
        public static final int PRIMITIVE_SLOW_RISE = 5;
        public static final int PRIMITIVE_SPIN = 3;
        public static final int PRIMITIVE_THUD = 2;
        public static final int PRIMITIVE_TICK = 7;

        public Composition() {
        }

        public android.os.VibrationEffect.Composition addPrimitive(int a0) {
            return null;
        }

        public android.os.VibrationEffect.Composition addPrimitive(int a0, float a1) {
            return null;
        }

        public android.os.VibrationEffect.Composition addPrimitive(int a0, float a1, int a2) {
            return null;
        }

        public android.os.VibrationEffect compose() {
            return null;
        }
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
