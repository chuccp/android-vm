package java.net;

import java.io.FileDescriptor;

/** VM seam for SocketInputStream read natives. */
final class VmSocketInputStream {
    private VmSocketInputStream() {
    }

    static native int socketRead0(
            SocketInputStream self, FileDescriptor fd,
            byte[] b, int off, int len, int timeout);

    static native void init();
}
