package android.opengl;

/**
 * Guest 侧 android.opengl.GLUtils（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class GLUtils {

    public GLUtils() {
    }

    public static int getInternalFormat(android.graphics.Bitmap a0) {
        return 0;
    }

    public static int getType(android.graphics.Bitmap a0) {
        return 0;
    }

    public static void texImage2D(int a0, int a1, int a2, android.graphics.Bitmap a3, int a4) {
    }

    public static void texImage2D(int a0, int a1, int a2, android.graphics.Bitmap a3, int a4, int a5) {
    }

    public static void texImage2D(int a0, int a1, android.graphics.Bitmap a2, int a3) {
    }

    public static void texSubImage2D(int a0, int a1, int a2, int a3, android.graphics.Bitmap a4) {
    }

    public static void texSubImage2D(int a0, int a1, int a2, int a3, android.graphics.Bitmap a4, int a5, int a6) {
    }

    public static java.lang.String getEGLErrorString(int a0) {
        return null;
    }
}
