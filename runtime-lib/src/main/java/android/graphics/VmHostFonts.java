package android.graphics;

/** Narrow host seam for the real Android font stack. */
public final class VmHostFonts {
    private VmHostFonts() {
    }

    public static native boolean available();

    public static native long createFromFamily(String family, int style);

    public static native long createFromFile(String path, int style);

    public static native long restyle(long baseHandle, int style);

    public static native long createFromResource(int resourceId, int style);

    public static native float measureText(long handle, String text, float sizePx);

    public static native boolean fontMetrics(long handle, float sizePx, int[] out);
}
