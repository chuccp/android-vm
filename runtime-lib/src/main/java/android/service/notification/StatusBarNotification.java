package android.service.notification;

/**
 * Guest 侧 android.service.notification.StatusBarNotification（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class StatusBarNotification implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public StatusBarNotification() {
    }

    public StatusBarNotification(java.lang.String a0, java.lang.String a1, int a2, java.lang.String a3, int a4, int a5, int a6, android.app.Notification a7, android.os.UserHandle a8, long a9) {
    }

    public StatusBarNotification(android.os.Parcel a0) {
    }

    public boolean isGroup() {
        return false;
    }

    public boolean isAppGroup() {
        return false;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public android.service.notification.StatusBarNotification clone() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean isOngoing() {
        return false;
    }

    public boolean isClearable() {
        return false;
    }

    public int getUserId() {
        return 0;
    }

    public java.lang.String getPackageName() {
        return null;
    }

    public int getId() {
        return 0;
    }

    public java.lang.String getTag() {
        return null;
    }

    public int getUid() {
        return 0;
    }

    public java.lang.String getOpPkg() {
        return null;
    }

    public android.app.Notification getNotification() {
        return null;
    }

    public android.os.UserHandle getUser() {
        return null;
    }

    public long getPostTime() {
        return 0L;
    }

    public java.lang.String getKey() {
        return null;
    }

    public java.lang.String getGroupKey() {
        return null;
    }

    public void setOverrideGroupKey(java.lang.String a0) {
    }

    public java.lang.String getOverrideGroupKey() {
        return null;
    }
}
