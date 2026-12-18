package android.app;

/**
 * Guest 侧 android.app.PendingIntent（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PendingIntent implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int FLAG_ALLOW_UNSAFE_IMPLICIT_INTENT = 16777216;
    public static final int FLAG_CANCEL_CURRENT = 268435456;
    public static final int FLAG_IMMUTABLE = 67108864;
    public static final int FLAG_MUTABLE = 33554432;
    public static final int FLAG_NO_CREATE = 536870912;
    public static final int FLAG_ONE_SHOT = 1073741824;
    public static final int FLAG_UPDATE_CURRENT = 134217728;

    public PendingIntent() {
    }

    public static android.app.PendingIntent getActivity(android.content.Context a0, int a1, android.content.Intent a2, int a3) {
        return null;
    }

    public static android.app.PendingIntent getActivity(android.content.Context a0, int a1, android.content.Intent a2, int a3, android.os.Bundle a4) {
        return null;
    }

    public static android.app.PendingIntent getActivities(android.content.Context a0, int a1, android.content.Intent[] a2, int a3) {
        return null;
    }

    public static android.app.PendingIntent getActivities(android.content.Context a0, int a1, android.content.Intent[] a2, int a3, android.os.Bundle a4) {
        return null;
    }

    public static android.app.PendingIntent getBroadcast(android.content.Context a0, int a1, android.content.Intent a2, int a3) {
        return null;
    }

    public static android.app.PendingIntent getService(android.content.Context a0, int a1, android.content.Intent a2, int a3) {
        return null;
    }

    public static android.app.PendingIntent getForegroundService(android.content.Context a0, int a1, android.content.Intent a2, int a3) {
        return null;
    }

    public android.content.IntentSender getIntentSender() {
        return null;
    }

    public void cancel() {
    }

    public void send() {
    }

    public void send(int a0) {
    }

    public void send(android.content.Context a0, int a1, android.content.Intent a2) {
    }

    public void send(android.os.Bundle a0) {
    }

    public void send(int a0, android.app.PendingIntent.OnFinished a1, android.os.Handler a2) {
    }

    public void send(android.content.Context a0, int a1, android.content.Intent a2, android.app.PendingIntent.OnFinished a3, android.os.Handler a4) {
    }

    public void send(android.content.Context a0, int a1, android.content.Intent a2, android.app.PendingIntent.OnFinished a3, android.os.Handler a4, java.lang.String a5) {
    }

    public void send(android.content.Context a0, int a1, android.content.Intent a2, android.app.PendingIntent.OnFinished a3, android.os.Handler a4, java.lang.String a5, android.os.Bundle a6) {
    }

    public java.lang.String getTargetPackage() {
        return null;
    }

    public java.lang.String getCreatorPackage() {
        return null;
    }

    public int getCreatorUid() {
        return 0;
    }

    public android.os.UserHandle getCreatorUserHandle() {
        return null;
    }

    public boolean isImmutable() {
        return false;
    }

    public boolean isActivity() {
        return false;
    }

    public boolean isForegroundService() {
        return false;
    }

    public boolean isService() {
        return false;
    }

    public boolean isBroadcast() {
        return false;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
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

    public static void writePendingIntentOrNullToParcel(android.app.PendingIntent a0, android.os.Parcel a1) {
    }

    public static android.app.PendingIntent readPendingIntentOrNullFromParcel(android.os.Parcel a0) {
        return null;
    }

    public class CanceledException extends android.util.AndroidException {

        public CanceledException() {
        }

        public CanceledException(java.lang.String a0) {
        }

        public CanceledException(java.lang.Exception a0) {
        }
    }

    public interface OnFinished {

        default void onSendFinished(android.app.PendingIntent a0, android.content.Intent a1, int a2, java.lang.String a3, android.os.Bundle a4) {
        }
    }
}
