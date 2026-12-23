package java.nio.file;

import java.net.URI;

/** VM seam for guest path to URI conversion. */
final class VmPathSupport {
    private VmPathSupport() {
    }

    static native URI nativeToUri(String path);
}
