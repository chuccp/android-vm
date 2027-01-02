package android.opengl;

/**
 * Guest 侧 android.opengl.GLUtils（AOSP 公开面补齐）。
 *
 * <p>位图纹理上传走 native 层，把 Guest Bitmap 的 ARGB_8888 堆外像素按目标
 * internalFormat/type 转换后交给当前 GL 上下文；格式与 type 的推导遵循 AOSP
 * Bitmap.Config 映射。
 */
public final class GLUtils {

    public GLUtils() {
    }

    public static int getInternalFormat(android.graphics.Bitmap bitmap) {
        if (bitmap == null) {
            throw new NullPointerException("bitmap == null");
        }
        android.graphics.Bitmap.Config config = bitmap.getConfig();
        if (config == android.graphics.Bitmap.Config.ALPHA_8) {
            return 0x1906; // GL_ALPHA
        }
        if (config == android.graphics.Bitmap.Config.RGB_565) {
            return 0x1907; // GL_RGB
        }
        if (config == android.graphics.Bitmap.Config.ARGB_4444
                || config == android.graphics.Bitmap.Config.ARGB_8888) {
            return 0x1908; // GL_RGBA
        }
        throw new IllegalArgumentException("Unsupported bitmap config: " + config);
    }

    public static int getType(android.graphics.Bitmap bitmap) {
        if (bitmap == null) {
            throw new NullPointerException("bitmap == null");
        }
        android.graphics.Bitmap.Config config = bitmap.getConfig();
        if (config == android.graphics.Bitmap.Config.ARGB_4444) {
            return 0x8033; // GL_UNSIGNED_SHORT_4_4_4_4
        }
        if (config == android.graphics.Bitmap.Config.RGB_565) {
            return 0x8363; // GL_UNSIGNED_SHORT_5_6_5
        }
        if (config == android.graphics.Bitmap.Config.ARGB_8888
                || config == android.graphics.Bitmap.Config.ALPHA_8) {
            return 0x1401; // GL_UNSIGNED_BYTE
        }
        throw new IllegalArgumentException("Unsupported bitmap config: " + config);
    }

    public static void texImage2D(int target, int level, int internalformat,
                                  android.graphics.Bitmap bitmap, int border) {
        texImage2D(target, level, internalformat, bitmap, getType(bitmap), border);
    }

    public static native void texImage2D(int target, int level, int internalformat,
                                         android.graphics.Bitmap bitmap, int type, int border);

    public static void texImage2D(int target, int level, android.graphics.Bitmap bitmap,
                                  int border) {
        texImage2D(target, level, getInternalFormat(bitmap), bitmap, getType(bitmap), border);
    }

    public static void texSubImage2D(int target, int level, int xoffset, int yoffset,
                                     android.graphics.Bitmap bitmap) {
        texSubImage2D(target, level, xoffset, yoffset, bitmap,
                getInternalFormat(bitmap), getType(bitmap));
    }

    public static native void texSubImage2D(int target, int level, int xoffset, int yoffset,
                                            android.graphics.Bitmap bitmap, int format, int type);

    public static java.lang.String getEGLErrorString(int error) {
        return null;
    }
}
