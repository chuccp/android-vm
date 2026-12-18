package android.app;

/**
 * Guest 侧 android.app.RemoteAction（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RemoteAction implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public RemoteAction() {
    }

    public RemoteAction(android.graphics.drawable.Icon a0, java.lang.CharSequence a1, java.lang.CharSequence a2, android.app.PendingIntent a3) {
    }

    public void setEnabled(boolean a0) {
    }

    public boolean isEnabled() {
        return false;
    }

    public void setShouldShowIcon(boolean a0) {
    }

    public boolean shouldShowIcon() {
        return false;
    }

    public android.graphics.drawable.Icon getIcon() {
        return null;
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public java.lang.CharSequence getContentDescription() {
        return null;
    }

    public android.app.PendingIntent getActionIntent() {
        return null;
    }

    public android.app.RemoteAction clone() {
        return null;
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

    public void dump(java.lang.String a0, java.io.PrintWriter a1) {
    }
}
