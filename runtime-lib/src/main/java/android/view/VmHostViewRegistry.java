package android.view;

/** Looks up a host-backed View by its Guest View id. */
public final class VmHostViewRegistry {
    private VmHostViewRegistry() {
    }

    public static native View findView(int id);
}
