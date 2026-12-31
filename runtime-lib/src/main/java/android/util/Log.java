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
        return VmHostLog.println(WARN, tag, msg + formatThrowable(tr));
    }

    public static int e(String tag, String msg) {
        return VmHostLog.println(ERROR, tag, msg);
    }

    public static int e(String tag, String msg, Throwable tr) {
        return VmHostLog.println(ERROR, tag, msg + formatThrowable(tr));
    }

    /** 与 AOSP Log 一致：随消息输出异常类型、消息与栈帧（供诊断/日志消费）。 */
    public static String formatThrowable(Throwable tr) {
        if (tr == null) return "";
        StringBuilder sb = new StringBuilder("\n");
        int depth = 0;
        Throwable cur = tr;
        while (cur != null && depth < 4) {
            if (depth > 0) sb.append("Caused by: ");
            sb.append(cur.toString()).append('\n');
            StackTraceElement[] st = cur.getStackTrace();
            if (st != null) {
                for (int i = 0; i < st.length && i < 40; i++) {
                    sb.append("    at ").append(st[i]).append('\n');
                }
            }
            Throwable[] sup = cur.getSuppressed();
            if (sup != null) {
                for (int i = 0; i < sup.length && i < 4; i++) {
                    sb.append("    Suppressed: ").append(sup[i]).append('\n');
                }
            }
            cur = cur.getCause();
            depth++;
        }
        return sb.toString();
    }

    public static int println(int priority, String tag, String msg) {
        return VmHostLog.println(priority, tag, msg);
    }

    public static boolean isLoggable(String tag, int level) {
        return true;
    }

    public static String getStackTraceString(Throwable tr) {
        if (tr != null) {
            try { Log.w("NestVmTrace", "stackstr " + tr); } catch (Throwable ignored) {}
        }
        return tr == null ? "" : tr.toString();
    }
}
