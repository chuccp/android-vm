package android.app.job;

/**
 * Guest 侧 android.app.job.JobInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class JobInfo implements android.os.Parcelable {

    public static final int BACKOFF_POLICY_EXPONENTIAL = 1;
    public static final int BACKOFF_POLICY_LINEAR = 0;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final long DEFAULT_INITIAL_BACKOFF_MILLIS = 30000L;
    public static final long MAX_BACKOFF_DELAY_MILLIS = 18000000L;
    public static final int NETWORK_BYTES_UNKNOWN = -1;
    public static final int NETWORK_TYPE_ANY = 1;
    public static final int NETWORK_TYPE_CELLULAR = 4;
    public static final int NETWORK_TYPE_METERED = 4;
    public static final int NETWORK_TYPE_NONE = 0;
    public static final int NETWORK_TYPE_NOT_ROAMING = 3;
    public static final int NETWORK_TYPE_UNMETERED = 2;
    public static final int PRIORITY_DEFAULT = 300;
    public static final int PRIORITY_HIGH = 400;
    public static final int PRIORITY_LOW = 200;
    public static final int PRIORITY_MAX = 500;
    public static final int PRIORITY_MIN = 100;

    public JobInfo() {
    }

    public static long getMinPeriodMillis() {
        return 0L;
    }

    public static long getMinFlexMillis() {
        return 0L;
    }

    public int getId() {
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

    public android.content.ComponentName getService() {
        return null;
    }

    public int getPriority() {
        return 0;
    }

    public boolean isRequireCharging() {
        return false;
    }

    public boolean isRequireBatteryNotLow() {
        return false;
    }

    public boolean isRequireDeviceIdle() {
        return false;
    }

    public boolean isRequireStorageNotLow() {
        return false;
    }

    public android.app.job.JobInfo.TriggerContentUri[] getTriggerContentUris() {
        return null;
    }

    public long getTriggerContentUpdateDelay() {
        return 0L;
    }

    public long getTriggerContentMaxDelay() {
        return 0L;
    }

    public int getNetworkType() {
        return 0;
    }

    public android.net.NetworkRequest getRequiredNetwork() {
        return null;
    }

    public long getEstimatedNetworkDownloadBytes() {
        return 0L;
    }

    public long getEstimatedNetworkUploadBytes() {
        return 0L;
    }

    public long getMinimumNetworkChunkBytes() {
        return 0L;
    }

    public long getMinLatencyMillis() {
        return 0L;
    }

    public long getMaxExecutionDelayMillis() {
        return 0L;
    }

    public boolean isPeriodic() {
        return false;
    }

    public boolean isPersisted() {
        return false;
    }

    public long getIntervalMillis() {
        return 0L;
    }

    public long getFlexMillis() {
        return 0L;
    }

    public long getInitialBackoffMillis() {
        return 0L;
    }

    public int getBackoffPolicy() {
        return 0;
    }

    public java.util.Set getDebugTags() {
        return null;
    }

    public java.lang.String getTraceTag() {
        return null;
    }

    public boolean isExpedited() {
        return false;
    }

    public boolean isUserInitiated() {
        return false;
    }

    public boolean isImportantWhileForeground() {
        return false;
    }

    public boolean isPrefetch() {
        return false;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(int a0, android.content.ComponentName a1) {
        }

        public android.app.job.JobInfo.Builder addDebugTag(java.lang.String a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder removeDebugTag(java.lang.String a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setPriority(int a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setExtras(android.os.PersistableBundle a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setTransientExtras(android.os.Bundle a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setClipData(android.content.ClipData a0, int a1) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiredNetworkType(int a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiredNetwork(android.net.NetworkRequest a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setEstimatedNetworkBytes(long a0, long a1) {
            return null;
        }

        public android.app.job.JobInfo.Builder setMinimumNetworkChunkBytes(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiresCharging(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiresBatteryNotLow(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiresDeviceIdle(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setRequiresStorageNotLow(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder addTriggerContentUri(android.app.job.JobInfo.TriggerContentUri a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setTriggerContentUpdateDelay(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setTriggerContentMaxDelay(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setPeriodic(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setPeriodic(long a0, long a1) {
            return null;
        }

        public android.app.job.JobInfo.Builder setMinimumLatency(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setOverrideDeadline(long a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setBackoffCriteria(long a0, int a1) {
            return null;
        }

        public android.app.job.JobInfo.Builder setExpedited(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setUserInitiated(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setImportantWhileForeground(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setPrefetch(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setPersisted(boolean a0) {
            return null;
        }

        public android.app.job.JobInfo.Builder setTraceTag(java.lang.String a0) {
            return null;
        }

        public android.app.job.JobInfo build() {
            return null;
        }
    }

    public final class TriggerContentUri implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int FLAG_NOTIFY_FOR_DESCENDANTS = 1;

        public TriggerContentUri() {
        }

        public TriggerContentUri(android.net.Uri a0, int a1) {
        }

        public android.net.Uri getUri() {
            return null;
        }

        public int getFlags() {
            return 0;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }
}
