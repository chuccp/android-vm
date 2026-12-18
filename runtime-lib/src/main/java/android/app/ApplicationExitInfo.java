package android.app;

/**
 * AOSP android.app.ApplicationExitInfo：进程退出原因记录（API 30+）。
 *
 * <p>本 VM 不保留进程退出历史：{@link ActivityManager#getHistoricalProcessExitReasons}
 * 恒返回空列表。本类只提供 AOSP 的公开签名与常量，供调用方做类型/描述符解析，
 * 不伪造退出记录。
 */
public class ApplicationExitInfo {

    public static final int REASON_UNKNOWN = 0;
    public static final int REASON_EXIT_SELF = 1;
    public static final int REASON_SIGNALED = 2;
    public static final int REASON_LOW_MEMORY = 3;
    public static final int REASON_CRASH = 4;
    public static final int REASON_CRASH_NATIVE = 5;
    public static final int REASON_ANR = 6;
    public static final int REASON_INITIALIZATION_FAILURE = 7;
    public static final int REASON_PERMISSION_CHANGE = 8;
    public static final int REASON_EXCESSIVE_RESOURCE_USAGE = 9;
    public static final int REASON_OTHER = 10;
    public static final int REASON_FREEZER = 11;
    public static final int REASON_PACKAGE_UPDATED = 12;
    public static final int REASON_PACKAGE_REMOVED = 13;

    private final int mPid;
    private final String mProcessName;
    private final int mReason;
    private final int mStatus;
    private final long mTimestamp;
    private final int mDefiningUid;
    private final int mRss;
    private final int mPss;
    private final int mImportance;

    public ApplicationExitInfo() {
        this(0, null, REASON_UNKNOWN, 0, 0L, 0, 0, 0);
    }

    public ApplicationExitInfo(int pid, String processName, int reason, int status,
                               long timestamp, int definingUid, int rss, int pss) {
        mPid = pid;
        mProcessName = processName;
        mReason = reason;
        mStatus = status;
        mTimestamp = timestamp;
        mDefiningUid = definingUid;
        mRss = rss;
        mPss = pss;
        mImportance = 0;
    }

    public int getPid() { return mPid; }
    public String getProcessName() { return mProcessName; }
    public int getReason() { return mReason; }
    public int getStatus() { return mStatus; }
    public long getTimestamp() { return mTimestamp; }
    public int getDefiningUid() { return mDefiningUid; }
    public int getRss() { return mRss; }
    public int getPss() { return mPss; }
    public int getImportance() { return mImportance; }

    /** VM 无崩溃转储：恒返回 null（AOSP 在无 trace 时同样返回 null）。 */
    public java.io.InputStream getTraceInputStream() {
        return null;
    }

    @Override
    public String toString() {
        return "ApplicationExitInfo{pid=" + mPid + ", reason=" + mReason + "}";
    }
}
