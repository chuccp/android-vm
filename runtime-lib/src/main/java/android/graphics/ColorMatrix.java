package android.graphics;

/**
 * Guest 侧 android.graphics.ColorMatrix（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ColorMatrix {

    public ColorMatrix() {
    }

    public ColorMatrix(float[] a0) {
    }

    public ColorMatrix(android.graphics.ColorMatrix a0) {
    }

    public float[] getArray() {
        return null;
    }

    public void reset() {
    }

    public void set(android.graphics.ColorMatrix a0) {
    }

    public void set(float[] a0) {
    }

    public void setScale(float a0, float a1, float a2, float a3) {
    }

    public void setRotate(int a0, float a1) {
    }

    public void setConcat(android.graphics.ColorMatrix a0, android.graphics.ColorMatrix a1) {
    }

    public void preConcat(android.graphics.ColorMatrix a0) {
    }

    public void postConcat(android.graphics.ColorMatrix a0) {
    }

    public void setSaturation(float a0) {
    }

    public void setRGB2YUV() {
    }

    public void setYUV2RGB() {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }
}
