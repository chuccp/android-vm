package java.nio.file;

import java.net.URI;

/** VM seam for guest path to URI conversion. */
final class VmGuestPath {
    private VmGuestPath() {
    }

    static native URI nativeToUri(String path);
}
