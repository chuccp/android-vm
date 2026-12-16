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
        return VmProcess.myPid();
    }

    public static int myTid() {
        return VmProcess.myTid();
    }

    public static int myUid() {
        return VmProcess.myUid();
    }

    public static String myProcessName() {
        return VmProcess.myProcessName();
    }

    public static UserHandle myUserHandle() {
        return VmProcess.myUserHandle();
    }

    public static int getUidForPid(int pid) {
        return myUid();
    }

    public static boolean isApplicationUid(int uid) {
        return uid >= FIRST_APPLICATION_UID && uid <= LAST_APPLICATION_UID;
    }

    public static void setThreadPriority(int priority) {
    }

    public static void killProcess(int pid) {
    }
}
