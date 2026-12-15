package java.util.zip;

/** VM seam for zlib inflater natives. */
final class VmInflater {
    private VmInflater() {
    }

    static native long init(boolean nowrap);

    static native int nativeInflate(
            long handle, byte[] input, int inputOffset, int inputLength,
            byte[] output, int outputOffset, int outputLength);

    static native void nativeSetDictionary(
            long handle, byte[] dictionary, int offset, int length);

    static native int nativeRemaining(long handle);

    static native boolean nativeNeedsDictionary(long handle);

    static native boolean nativeFinished(long handle);

    static native int nativeAdler(long handle);

    static native void nativeReset(long handle);

    static native void nativeEnd(long handle);
}
