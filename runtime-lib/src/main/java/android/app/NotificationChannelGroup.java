package android.app;

/**
 * Guest 侧 android.app.NotificationChannelGroup（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NotificationChannelGroup implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public NotificationChannelGroup() {
    }

    public NotificationChannelGroup(java.lang.String a0, java.lang.CharSequence a1) {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String getId() {
        return null;
    }

    public java.lang.CharSequence getName() {
        return null;
    }

    public java.lang.String getDescription() {
        return null;
    }

    public java.util.List getChannels() {
        return null;
    }

    public boolean isBlocked() {
        return false;
    }

    public void setDescription(java.lang.String a0) {
    }

    public int describeContents() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public android.app.NotificationChannelGroup clone() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }
}
