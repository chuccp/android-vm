package android.app.job;

/**
 * Guest 侧 android.app.job.JobWorkItem（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class JobWorkItem implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public JobWorkItem() {
    }

    public JobWorkItem(android.content.Intent a0) {
    }

    public JobWorkItem(android.content.Intent a0, long a1, long a2) {
    }

    public JobWorkItem(android.content.Intent a0, long a1, long a2, long a3) {
    }

    public android.os.PersistableBundle getExtras() {
        return null;
    }

    public android.content.Intent getIntent() {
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

    public int getDeliveryCount() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public final class Builder {

        public Builder() {
        }

        public android.app.job.JobWorkItem.Builder setExtras(android.os.PersistableBundle a0) {
            return null;
        }

        public android.app.job.JobWorkItem.Builder setIntent(android.content.Intent a0) {
            return null;
        }

        public android.app.job.JobWorkItem.Builder setEstimatedNetworkBytes(long a0, long a1) {
            return null;
        }

        public android.app.job.JobWorkItem.Builder setMinimumNetworkChunkBytes(long a0) {
            return null;
        }

        public android.app.job.JobWorkItem build() {
            return null;
        }
    }
}
