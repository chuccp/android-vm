package android.util;

/**
 * Guest 侧 android.util.Log（lib 实现）。
 *
 * <p>语义面（优先级常量、方法形状、isLoggable）全在这里；真正的输出落到宿主
 * logcat，经 {@link VmHostLog} 一条窄缝借用，不由宿主类顶替本类。
 *
 * <p>已知简化：带 Throwable 的重载只输出 msg（不拼栈），因为 guest 侧还没有
 * StringWriter/PrintWriter 这类栈格式化面。
 */
public final class Log {
    public static final int VERBOSE = 2;
    public static final int DEBUG = 3;
    public static final int INFO = 4;
    public static final int WARN = 5;
    public static final int ERROR = 6;
    public static final int ASSERT = 7;

    private Log() {
    }

    public static int v(String tag, String msg) {
        return VmHostLog.println(VERBOSE, tag, msg);
    }

    public static int v(String tag, String msg, Throwable tr) {
        return VmHostLog.println(VERBOSE, tag, msg);
    }

    public static int d(String tag, String msg) {
        return VmHostLog.println(DEBUG, tag, msg);
    }

    public static int d(String tag, String msg, Throwable tr) {
        return VmHostLog.println(DEBUG, tag, msg);
    }

    public static int i(String tag, String msg) {
        return VmHostLog.println(INFO, tag, msg);
    }

    public static int i(String tag, String msg, Throwable tr) {
        return VmHostLog.println(INFO, tag, msg);
    }

    public static int w(String tag, String msg) {
        return VmHostLog.println(WARN, tag, msg);
    }

    public static int w(String tag, String msg, Throwable tr) {
        return VmHostLog.println(WARN, tag, msg);
    }

    public static int e(String tag, String msg) {
        return VmHostLog.println(ERROR, tag, msg);
    }

    public static int e(String tag, String msg, Throwable tr) {
        return VmHostLog.println(ERROR, tag, msg);
    }

    public static int println(int priority, String tag, String msg) {
        return VmHostLog.println(priority, tag, msg);
    }

    public static boolean isLoggable(String tag, int level) {
        return true;
    }

    public static String getStackTraceString(Throwable tr) {
        return tr == null ? "" : tr.toString();
    }
}
