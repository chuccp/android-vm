package android.content;

/**
 * Guest 侧 android.content.UriPermission（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class UriPermission implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final long INVALID_TIME = -9223372036854775808L;

    public UriPermission() {
    }

    public android.net.Uri getUri() {
        return null;
    }

    public boolean isReadPermission() {
        return false;
    }

    public boolean isWritePermission() {
        return false;
    }

    public long getPersistedTime() {
        return 0L;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
