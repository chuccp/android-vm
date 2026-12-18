package android.os;

/**
 * Guest 侧 android.os.FileUtils（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class FileUtils {

    public FileUtils() {
    }

    public static long copy(java.io.InputStream a0, java.io.OutputStream a1) {
        return 0L;
    }

    public static long copy(java.io.InputStream a0, java.io.OutputStream a1, android.os.CancellationSignal a2, java.util.concurrent.Executor a3, android.os.FileUtils.ProgressListener a4) {
        return 0L;
    }

    public static long copy(java.io.FileDescriptor a0, java.io.FileDescriptor a1) {
        return 0L;
    }

    public static long copy(java.io.FileDescriptor a0, java.io.FileDescriptor a1, android.os.CancellationSignal a2, java.util.concurrent.Executor a3, android.os.FileUtils.ProgressListener a4) {
        return 0L;
    }

    public static void closeQuietly(java.lang.AutoCloseable a0) {
    }

    public static void closeQuietly(java.io.FileDescriptor a0) {
    }

    public interface ProgressListener {

        default void onProgress(long a0) {
        }
    }
}
