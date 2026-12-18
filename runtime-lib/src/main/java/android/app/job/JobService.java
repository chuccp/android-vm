package android.app.job;

/**
 * Guest 侧 android.app.job.JobService（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class JobService extends android.app.Service {

    public static final int JOB_END_NOTIFICATION_POLICY_DETACH = 0;
    public static final int JOB_END_NOTIFICATION_POLICY_REMOVE = 1;
    public static final java.lang.String PERMISSION_BIND = "android.permission.BIND_JOB_SERVICE";

    public JobService() {
    }

    public android.os.IBinder onBind(android.content.Intent a0) {
        return null;
    }

    public void jobFinished(android.app.job.JobParameters a0, boolean a1) {
    }

    public boolean onStartJob(android.app.job.JobParameters a0) {
        return false;
    }

    public boolean onStopJob(android.app.job.JobParameters a0) {
        return false;
    }

    public void onNetworkChanged(android.app.job.JobParameters a0) {
    }

    public void updateEstimatedNetworkBytes(android.app.job.JobParameters a0, long a1, long a2) {
    }

    public void updateEstimatedNetworkBytes(android.app.job.JobParameters a0, android.app.job.JobWorkItem a1, long a2, long a3) {
    }

    public void updateTransferredNetworkBytes(android.app.job.JobParameters a0, long a1, long a2) {
    }

    public void updateTransferredNetworkBytes(android.app.job.JobParameters a0, android.app.job.JobWorkItem a1, long a2, long a3) {
    }

    public void setNotification(android.app.job.JobParameters a0, int a1, android.app.Notification a2, int a3) {
    }
}
