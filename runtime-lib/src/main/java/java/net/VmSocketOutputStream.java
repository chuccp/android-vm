package java.net;

import java.io.FileDescriptor;

/** VM seam for SocketOutputStream write natives. */
final class VmSocketOutputStream {
    private VmSocketOutputStream() {
    }

    static native void socketWrite0(
            SocketOutputStream self, FileDescriptor fd,
            byte[] b, int off, int len);

    static native void init();
}
