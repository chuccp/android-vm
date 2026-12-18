package android.app.job;

/**
 * Guest 侧 android.app.job.JobParameters（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class JobParameters implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int STOP_REASON_APP_STANDBY = 12;
    public static final int STOP_REASON_BACKGROUND_RESTRICTION = 11;
    public static final int STOP_REASON_CANCELLED_BY_APP = 1;
    public static final int STOP_REASON_CONSTRAINT_BATTERY_NOT_LOW = 5;
    public static final int STOP_REASON_CONSTRAINT_CHARGING = 6;
    public static final int STOP_REASON_CONSTRAINT_CONNECTIVITY = 7;
    public static final int STOP_REASON_CONSTRAINT_DEVICE_IDLE = 8;
    public static final int STOP_REASON_CONSTRAINT_STORAGE_NOT_LOW = 9;
    public static final int STOP_REASON_DEVICE_STATE = 4;
    public static final int STOP_REASON_ESTIMATED_APP_LAUNCH_TIME_CHANGED = 15;
    public static final int STOP_REASON_PREEMPT = 2;
    public static final int STOP_REASON_QUOTA = 10;
    public static final int STOP_REASON_SYSTEM_PROCESSING = 14;
    public static final int STOP_REASON_TIMEOUT = 3;
    public static final int STOP_REASON_UNDEFINED = 0;
    public static final int STOP_REASON_USER = 13;

    public JobParameters() {
    }

    public int getJobId() {
        return 0;
    }

    public java.lang.String getJobNamespace() {
        return null;
    }

    public int getStopReason() {
        return 0;
    }

    public android.os.PersistableBundle getExtras() {
        return null;
    }

    public android.os.Bundle getTransientExtras() {
        return null;
    }

    public android.content.ClipData getClipData() {
        return null;
    }

    public int getClipGrantFlags() {
        return 0;
    }

    public boolean isExpeditedJob() {
        return false;
    }

    public boolean isUserInitiatedJob() {
        return false;
    }

    public boolean isOverrideDeadlineExpired() {
        return false;
    }

    public android.net.Uri[] getTriggeredContentUris() {
        return null;
    }

    public java.lang.String[] getTriggeredContentAuthorities() {
        return null;
    }

    public android.net.Network getNetwork() {
        return null;
    }

    public android.app.job.JobWorkItem dequeueWork() {
        return null;
    }

    public void completeWork(android.app.job.JobWorkItem a0) {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
