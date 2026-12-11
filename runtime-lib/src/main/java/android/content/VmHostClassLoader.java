package android.content;

/** Narrow seam exposing the active Guest application class loader. */
public final class VmHostClassLoader {
    private VmHostClassLoader() {
    }

    public static native ClassLoader get();
}
