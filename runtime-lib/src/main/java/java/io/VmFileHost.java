package java.io;

import java.net.URI;

/**
 * Narrow VM seam for java.io.File path and filesystem operations.
 *
 * <p>File owns the public path value and Java result shape. This class only
 * declares native operations; it has no file state or duplicate validation.
 */
final class VmFileHost {
    private VmFileHost() {
    }

    static native String resolvePath(String parent, String child);

    static native URI toURI(String path);

    static native boolean exists(String path);

    static native boolean isFile(String path);

    static native boolean isDirectory(String path);

    static native long length(String path);

    static native boolean canRead(String path);

    static native boolean canWrite(String path);

    static native boolean canExecute(String path);

    static native boolean setReadable(
            String path, boolean readable, boolean ownerOnly);

    static native boolean setWritable(
            String path, boolean writable, boolean ownerOnly);

    static native boolean setExecutable(
            String path, boolean executable, boolean ownerOnly);

    static native long lastModified(String path);

    static native boolean setLastModified(String path, long time);

    static native long space(String path, int kind);

    static native void deleteOnExit(String path);

    static native boolean mkdir(String path, boolean recursive);

    static native boolean create(String path);

    static native boolean delete(String path);

    static native boolean rename(String source, String target);

    static native String[] list(String path);
}
