package android.app;

/** Narrow native seam for the per-Activity FragmentManager singleton. */
public final class VmFragment {
    private VmFragment() {
    }

    public static native FragmentManager managerFor(Activity activity);
}
