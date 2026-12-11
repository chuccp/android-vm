package android.content.res;

/** Narrow bridge from Guest resource values to the active APK resource table. */
public final class VmHostResources {
    private VmHostResources() {
    }

    public static native Resources getAppResources(
            android.content.Context context);

    public static native String getString(Resources resources, int id);

    public static native int getColor(Resources resources, int id);

    public static native float getDimension(Resources resources, int id);

    public static native int getDimensionPixelOffset(Resources resources, int id);

    public static native int getDimensionPixelSize(Resources resources, int id);

    public static native int getInteger(Resources resources, int id);

    public static native boolean getBoolean(Resources resources, int id);
}
