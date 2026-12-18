package android.opengl;

/**
 * Guest 侧 android.opengl.Matrix（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Matrix {

    public Matrix() {
    }

    public static void multiplyMM(float[] a0, int a1, float[] a2, int a3, float[] a4, int a5) {
    }

    public static void multiplyMV(float[] a0, int a1, float[] a2, int a3, float[] a4, int a5) {
    }

    public static void transposeM(float[] a0, int a1, float[] a2, int a3) {
    }

    public static boolean invertM(float[] a0, int a1, float[] a2, int a3) {
        return false;
    }

    public static void orthoM(float[] a0, int a1, float a2, float a3, float a4, float a5, float a6, float a7) {
    }

    public static void frustumM(float[] a0, int a1, float a2, float a3, float a4, float a5, float a6, float a7) {
    }

    public static void perspectiveM(float[] a0, int a1, float a2, float a3, float a4, float a5) {
    }

    public static float length(float a0, float a1, float a2) {
        return 0.0f;
    }

    public static void setIdentityM(float[] a0, int a1) {
    }

    public static void scaleM(float[] a0, int a1, float[] a2, int a3, float a4, float a5, float a6) {
    }

    public static void scaleM(float[] a0, int a1, float a2, float a3, float a4) {
    }

    public static void translateM(float[] a0, int a1, float[] a2, int a3, float a4, float a5, float a6) {
    }

    public static void translateM(float[] a0, int a1, float a2, float a3, float a4) {
    }

    public static void rotateM(float[] a0, int a1, float[] a2, int a3, float a4, float a5, float a6, float a7) {
    }

    public static void rotateM(float[] a0, int a1, float a2, float a3, float a4, float a5) {
    }

    public static void setRotateM(float[] a0, int a1, float a2, float a3, float a4, float a5) {
    }

    public static void setRotateEulerM(float[] a0, int a1, float a2, float a3, float a4) {
    }

    public static void setRotateEulerM2(float[] a0, int a1, float a2, float a3, float a4) {
    }

    public static void setLookAtM(float[] a0, int a1, float a2, float a3, float a4, float a5, float a6, float a7, float a8, float a9, float a10) {
    }
}
