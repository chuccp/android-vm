package android.graphics;

/** Narrow host seam for Skia path boolean operations. */
public final class VmHostSkiaPath {
    private VmHostSkiaPath() {
    }

    public static native float[] op(float[] pathA, int fillA,
                                    float[] pathB, int fillB, int op);
}
