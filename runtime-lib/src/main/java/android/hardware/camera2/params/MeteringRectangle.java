package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.MeteringRectangle（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MeteringRectangle {

    public static final int METERING_WEIGHT_DONT_CARE = 0;
    public static final int METERING_WEIGHT_MAX = 1000;
    public static final int METERING_WEIGHT_MIN = 0;

    public MeteringRectangle() {
    }

    public MeteringRectangle(int a0, int a1, int a2, int a3, int a4) {
    }

    public MeteringRectangle(android.graphics.Point a0, android.util.Size a1, int a2) {
    }

    public MeteringRectangle(android.graphics.Rect a0, int a1) {
    }

    public int getX() {
        return 0;
    }

    public int getY() {
        return 0;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public int getMeteringWeight() {
        return 0;
    }

    public android.graphics.Point getUpperLeftPoint() {
        return null;
    }

    public android.util.Size getSize() {
        return null;
    }

    public android.graphics.Rect getRect() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public boolean equals(android.hardware.camera2.params.MeteringRectangle a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }
}
