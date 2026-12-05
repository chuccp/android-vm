package com.dexvm.runtime;

/** Guest-visible entry to the host Skia path worker. */
public final class SkiaPath {
    private SkiaPath() {
    }

    public static native float[] op(float[] pathA, int fillA, float[] pathB,
                                    int fillB, int pathOp);
}
