package android.view;

/**
 * Narrow host seam for host-backed Android View objects.
 *
 * <p>View fields and public semantics stay on the Guest View instance. This
 * class only forwards operations that require a real host View.
 */
public final class VmHostView {
    private VmHostView() {
    }

    public static native void bind(View view);

    public static native void setText(View view, CharSequence text);

    public static native CharSequence getText(View view);

    public static native void release(View view);
}
