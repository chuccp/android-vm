package android.os;

/**
 * Minimal AOSP android.os.Process surface for process/thread identity queries.
 */
public class Process {

    public static final int SYSTEM_UID = 1000;
    public static final int PHONE_UID = 1001;
    public static final int FIRST_APPLICATION_UID = 10000;
    public static final int LAST_APPLICATION_UID = 19999;
    public static final int THREAD_PRIORITY_DEFAULT = 0;
    public static final int THREAD_PRIORITY_BACKGROUND = 10;
    public static final int THREAD_PRIORITY_LOWEST = 19;

    public static int myPid() {
        return 1;
    }

    public static int myTid() {
        long id = Thread.currentThread().getId();
        return id > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) id;
    }

    public static int myUid() {
        return FIRST_APPLICATION_UID;
    }

    public static boolean isApplicationUid(int uid) {
        return uid >= FIRST_APPLICATION_UID && uid <= LAST_APPLICATION_UID;
    }

    public static void setThreadPriority(int priority) {
    }

    public static void killProcess(int pid) {
    }
}
