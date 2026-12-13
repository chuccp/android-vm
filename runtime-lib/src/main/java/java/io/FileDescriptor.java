package java.io;

/**
 * Guest 侧 java.io.FileDescriptor（lib owner）。
 *
 * <p>字段 {@code fd}（int）是 C++ 契约：VM 的 POSIX 面按名读写宿主 fd
 * （FDHostFd / FDSetHostFd）。ParcelFileDescriptor、FileInputStream 等都依赖它。
 */
public final class FileDescriptor {

    /** 宿主 fd；-1 表示未绑定。 */
    private int fd = -1;

    public static final FileDescriptor in = new FileDescriptor();
    public static final FileDescriptor out = new FileDescriptor();
    public static final FileDescriptor err = new FileDescriptor();

    public FileDescriptor() {
    }

    public boolean valid() {
        return fd >= 0;
    }

    public void sync() {
    }

    @Override
    public String toString() {
        return "FileDescriptor(fd=" + fd + ")";
    }
}
