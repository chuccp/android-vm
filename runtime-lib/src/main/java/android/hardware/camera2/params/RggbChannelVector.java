package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.RggbChannelVector（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RggbChannelVector {

    public static final int BLUE = 3;
    public static final int COUNT = 4;
    public static final int GREEN_EVEN = 1;
    public static final int GREEN_ODD = 2;
    public static final int RED = 0;

    public RggbChannelVector() {
    }

    public RggbChannelVector(float a0, float a1, float a2, float a3) {
    }

    public float getRed() {
        return 0.0f;
    }

    public float getGreenEven() {
        return 0.0f;
    }

    public float getGreenOdd() {
        return 0.0f;
    }

    public float getBlue() {
        return 0.0f;
    }

    public float getComponent(int a0) {
        return 0.0f;
    }

    public void copyTo(float[] a0, int a1) {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }
}
