package android.widget;

/** Host overlay bridge for Toast. */
public final class VmToast {
    private VmToast() {
    }

    public static native void show(Toast toast);
}
