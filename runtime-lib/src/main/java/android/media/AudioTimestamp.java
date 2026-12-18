package android.media;

/**
 * Guest 侧 android.media.AudioTimestamp（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class AudioTimestamp implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int TIMEBASE_BOOTTIME = 1;
    public static final int TIMEBASE_MONOTONIC = 0;
    public long framePosition = 0L;
    public long nanoTime = 0L;

    public AudioTimestamp() {
    }

    public java.lang.String toString() {
        return null;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }
}
