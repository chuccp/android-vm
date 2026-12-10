package android.view;

/**
 * Narrow probe seam for host-resident classes.
 *
 * <p>The class named by the caller is never defined in runtime-libs or the
 * guest APK. The host worker resolves it from the host app class loader,
 * constructs the View, and executes the probe method on host ART.
 */
public final class VmHostClass {
    private VmHostClass() {
    }

    public static native String probeHostViewClass(String className);
}
