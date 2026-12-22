package android.view;

/** VM bridge for host window insets and IME requests. */
public final class VmHostWindowInsets {
    private VmHostWindowInsets() {}

    public static native void show(int types);

    public static native void hide(int types);

    public static native void appearance(int appearance, int mask);

    /** 旧版 View.setSystemUiVisibility 标志位（FULLSCREEN / LIGHT_STATUS_BAR 等）。 */
    public static native void systemUiVisibility(int visibility);

    /** WindowManager.LayoutParams.flags（FLAG_FULLSCREEN 等）。 */
    public static native void windowFlags(int flags);

    /** Window.setStatusBarColor(color) 的实时颜色覆盖。 */
    public static native void statusBarColor(int color);

    public static native boolean showIme();

    public static native boolean hideIme();

    public static native int appliedCount(int kind);
}
