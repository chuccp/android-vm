package android.content;

/** Narrow seam exposing the active Guest application class loader. */
public final class VmClassLoader {
    private VmClassLoader() {
    }

    public static native ClassLoader get();
}
