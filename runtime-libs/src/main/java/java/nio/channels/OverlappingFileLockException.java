package java.nio.channels;

/**
 * 重叠文件锁异常（java.nio.channels.OverlappingFileLockException；
 * Guest 进程内文件锁区间重叠时由 FileLockImpl 抛出）。
 */
public class OverlappingFileLockException extends IllegalStateException {
    private static final long serialVersionUID = 1L;

    public OverlappingFileLockException() {
        super();
    }
}
