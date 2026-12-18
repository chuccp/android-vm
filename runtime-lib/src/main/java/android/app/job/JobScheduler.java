package android.app.job;

/**
 * Guest 侧 android.app.job.JobScheduler（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class JobScheduler {

    public static final int PENDING_JOB_REASON_APP = 1;
    public static final int PENDING_JOB_REASON_APP_STANDBY = 2;
    public static final int PENDING_JOB_REASON_BACKGROUND_RESTRICTION = 3;
    public static final int PENDING_JOB_REASON_CONSTRAINT_BATTERY_NOT_LOW = 4;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CHARGING = 5;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CONNECTIVITY = 6;
    public static final int PENDING_JOB_REASON_CONSTRAINT_CONTENT_TRIGGER = 7;
    public static final int PENDING_JOB_REASON_CONSTRAINT_DEVICE_IDLE = 8;
    public static final int PENDING_JOB_REASON_CONSTRAINT_MINIMUM_LATENCY = 9;
    public static final int PENDING_JOB_REASON_CONSTRAINT_PREFETCH = 10;
    public static final int PENDING_JOB_REASON_CONSTRAINT_STORAGE_NOT_LOW = 11;
    public static final int PENDING_JOB_REASON_DEVICE_STATE = 12;
    public static final int PENDING_JOB_REASON_EXECUTING = -1;
    public static final int PENDING_JOB_REASON_INVALID_JOB_ID = -2;
    public static final int PENDING_JOB_REASON_JOB_SCHEDULER_OPTIMIZATION = 13;
    public static final int PENDING_JOB_REASON_QUOTA = 14;
    public static final int PENDING_JOB_REASON_UNDEFINED = 0;
    public static final int PENDING_JOB_REASON_USER = 15;
    public static final int RESULT_FAILURE = 0;
    public static final int RESULT_SUCCESS = 1;

    public JobScheduler() {
    }

    public android.app.job.JobScheduler forNamespace(java.lang.String a0) {
        return null;
    }

    public java.lang.String getNamespace() {
        return null;
    }

    public int schedule(android.app.job.JobInfo a0) {
        return 0;
    }

    public int enqueue(android.app.job.JobInfo a0, android.app.job.JobWorkItem a1) {
        return 0;
    }

    public void cancel(int a0) {
    }

    public void cancelAll() {
    }

    public void cancelInAllNamespaces() {
    }

    public java.util.List getAllPendingJobs() {
        return null;
    }

    public java.util.Map getPendingJobsInAllNamespaces() {
        return null;
    }

    public android.app.job.JobInfo getPendingJob(int a0) {
        return null;
    }

    public int getPendingJobReason(int a0) {
        return 0;
    }

    public boolean canRunUserInitiatedJobs() {
        return false;
    }
}
