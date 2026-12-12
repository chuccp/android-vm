package android.content;

/** Host/VM identity seam for the current Guest app process. */
public final class VmIdentity {
    private VmIdentity() {
    }

    public static native String packageName();
}
