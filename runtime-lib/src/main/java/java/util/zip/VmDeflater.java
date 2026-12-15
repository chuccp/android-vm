package java.util.zip;

/** VM seam for zlib deflater natives. */
final class VmDeflater {
    private VmDeflater() {
    }

    static native long init(int level, int strategy, boolean nowrap);

    static native int nativeDeflate(
            long handle, byte[] input, int inputOffset, int inputLength,
            byte[] output, int outputOffset, int outputLength,
            int flush, int params);

    static native int nativeRemaining(long handle);

    static native void nativeSetDictionary(
            long handle, byte[] dictionary, int offset, int length);

    static native boolean nativeFinished(long handle);

    static native int nativeAdler(long handle);

    static native void nativeReset(long handle);

    static native void nativeEnd(long handle);
}
