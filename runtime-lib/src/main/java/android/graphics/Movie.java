package android.graphics;

/**
 * Guest 侧 android.graphics.Movie（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Movie {

    public Movie() {
    }

    public int width() {
        return 0;
    }

    public int height() {
        return 0;
    }

    public boolean isOpaque() {
        return false;
    }

    public int duration() {
        return 0;
    }

    public boolean setTime(int a0) {
        return false;
    }

    public void draw(android.graphics.Canvas a0, float a1, float a2, android.graphics.Paint a3) {
    }

    public void draw(android.graphics.Canvas a0, float a1, float a2) {
    }

    public static android.graphics.Movie decodeStream(java.io.InputStream a0) {
        return null;
    }

    public static android.graphics.Movie decodeByteArray(byte[] a0, int a1, int a2) {
        return null;
    }

    public static android.graphics.Movie decodeFile(java.lang.String a0) {
        return null;
    }

    public void finalize() {
    }
}
