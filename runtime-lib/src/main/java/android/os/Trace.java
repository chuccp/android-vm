package android.os;

/**
 * Guest 侧 android.os.Trace（lib 实现）。
 *
 * <p>纯状态面：AOSP 里这些方法是 ATrace/Systrace 的写入口，对渲染语义没有
 * 影响。缺失时 androidx.core.os.TraceCompat 会在 RecyclerView 创建 ViewHolder
 * 的路径上抛 NoClassDefFoundError，把整窗 measure 打断（首帧 bounds 全 0）。
 *
 * <p>这里保留完整方法形状（含 API 29 的异步分区与计数器），全部空实现。
 */
public final class Trace {
    private Trace() {
    }

    public static boolean isTagEnabled(long tag) {
        return false;
    }

    /** API 29 convenience wrapper used by androidx.tracing. */
    public static boolean isEnabled() {
        return false;
    }

    public static void beginSection(String sectionName) {
    }

    public static void endSection() {
    }

    public static void beginAsyncSection(String methodName, int cookie) {
    }

    public static void endAsyncSection(String methodName, int cookie) {
    }

    public static void setCounter(String counterName, int counterValue) {
    }

    public static void setCounter(String counterName, long counterValue) {
    }
}
