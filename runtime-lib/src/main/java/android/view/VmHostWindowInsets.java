package android.view;

/** VM bridge for host window insets and IME requests. */
public final class VmHostWindowInsets {
    private VmHostWindowInsets() {}

    public static native void show(int types);

    public static native void hide(int types);

    public static native void appearance(int appearance, int mask);

    public static native boolean showIme();

    public static native boolean hideIme();

    public static native int appliedCount(int kind);
}
