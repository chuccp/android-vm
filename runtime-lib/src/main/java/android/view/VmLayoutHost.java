package android.view;

/** Native layout engine seam used by VmLayoutInflater. */
public final class VmLayoutHost {
    private VmLayoutHost() {
    }

    public static native View inflate(LayoutInflater inflater, int resource,
                                      ViewGroup root, boolean attachToRoot);
}
