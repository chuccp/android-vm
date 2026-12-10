package android.content;

/** Host/VM identity seam for the current Guest app process. */
public final class VmHostIdentity {
    private VmHostIdentity() {
    }

    public static native String packageName();
}
