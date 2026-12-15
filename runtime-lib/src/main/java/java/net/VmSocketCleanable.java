package java.net;

/** VM seam for SocketCleanable close cleanup. */
final class VmSocketCleanable {
    private VmSocketCleanable() {
    }

    static native void cleanupClose0(int fd);
}
