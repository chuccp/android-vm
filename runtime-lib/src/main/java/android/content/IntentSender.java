package android.content;

/**
 * Guest 侧 android.content.IntentSender（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class IntentSender implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public IntentSender() {
    }

    public void sendIntent(android.content.Context a0, int a1, android.content.Intent a2, android.content.IntentSender.OnFinished a3, android.os.Handler a4) {
    }

    public void sendIntent(android.content.Context a0, int a1, android.content.Intent a2, android.content.IntentSender.OnFinished a3, android.os.Handler a4, java.lang.String a5) {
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

    public static void writeIntentSenderOrNullToParcel(android.content.IntentSender a0, android.os.Parcel a1) {
    }

    public static android.content.IntentSender readIntentSenderOrNullFromParcel(android.os.Parcel a0) {
        return null;
    }

    public interface OnFinished {

        default void onSendFinished(android.content.IntentSender a0, android.content.Intent a1, int a2, java.lang.String a3, android.os.Bundle a4) {
        }
    }

    public class SendIntentException extends android.util.AndroidException {

        public SendIntentException() {
        }

        public SendIntentException(java.lang.String a0) {
        }

        public SendIntentException(java.lang.Exception a0) {
        }
    }
}
