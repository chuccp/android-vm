package android.graphics;

/** AOSP android.graphics.PixelFormat 常量面。 */
public class PixelFormat {
    public static final int UNKNOWN = 0;
    public static final int TRANSLUCENT = -3;
    public static final int TRANSPARENT = -2;
    public static final int OPAQUE = -1;
    public static final int RGBA_8888 = 1;
    public static final int RGBX_8888 = 2;
    public static final int RGB_888 = 3;
    public static final int RGB_565 = 4;
    public static final int RGBA_4444 = 7;
    public static final int RGBA_F16 = 10;
    public static final int RGBA_1010102 = 43;
    public static final int YCbCr_420_SP = 17;
    public static final int YCbCr_422_SP = 16;

    public int bytesPerPixel;
    public int bitsPerPixel;

    public PixelFormat() {
    }

    public static void getPixelFormatInfo(int format, PixelFormat info) {
        if (info == null) return;
        info.bitsPerPixel = 32;
        info.bytesPerPixel = 4;
    }

    public static boolean formatHasAlpha(int format) {
        return format == RGBA_8888 || format == RGBA_4444 || format == TRANSLUCENT
                || format == TRANSPARENT || format == RGBA_F16 || format == RGBA_1010102;
    }
}