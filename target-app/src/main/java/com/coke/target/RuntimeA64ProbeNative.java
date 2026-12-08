package com.coke.target;

/** Native code executed by the Guest AArch64 machine. */
final class RuntimeA64ProbeNative {
    static {
        System.loadLibrary("runtime_a64_probe");
    }

    private RuntimeA64ProbeNative() {}

    static native int nativeFpProbe();

    static native int nativeAtomicProbe();

    static native int nativeSimdProbe();
    static native int nativeJniAttachProbe();
    static native int nativeCheckJniProbe();
    static native int nativeSystemProbe();
    static native int nativeFaultProbe();
    static native int nativeMemoryProbe();
    static native int nativeCryptoProbe();
    static native int nativeJniGraphicsProbe(android.graphics.Bitmap bitmap);
}
