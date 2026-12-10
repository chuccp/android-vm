package android.widget;

/** Narrow host seam for Toast presentation. */
public final class VmHostToast {
    private VmHostToast() {
    }

    public static native void show(Toast toast);
}
