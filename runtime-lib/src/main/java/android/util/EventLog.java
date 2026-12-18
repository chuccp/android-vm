package android.util;

/**
 * Guest 侧 android.util.EventLog（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class EventLog {

    public EventLog() {
    }

    public static int writeEvent(int a0, int a1) {
        return 0;
    }

    public static int writeEvent(int a0, long a1) {
        return 0;
    }

    public static int writeEvent(int a0, float a1) {
        return 0;
    }

    public static int writeEvent(int a0, java.lang.String a1) {
        return 0;
    }

    public static int writeEvent(int a0, java.lang.Object[] a1) {
        return 0;
    }

    public static void readEvents(int[] a0, java.util.Collection a1) {
    }

    public static java.lang.String getTagName(int a0) {
        return null;
    }

    public static int getTagCode(java.lang.String a0) {
        return 0;
    }

    public final class Event {

        public Event() {
        }

        public int getProcessId() {
            return 0;
        }

        public int getThreadId() {
            return 0;
        }

        public long getTimeNanos() {
            return 0L;
        }

        public int getTag() {
            return 0;
        }

        public java.lang.Object getData() {
            return null;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }
}
