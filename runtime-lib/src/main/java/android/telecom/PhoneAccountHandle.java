package android.telecom;

/**
 * Guest 侧 android.telecom.PhoneAccountHandle（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PhoneAccountHandle implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public PhoneAccountHandle() {
    }

    public PhoneAccountHandle(android.content.ComponentName a0, java.lang.String a1) {
    }

    public PhoneAccountHandle(android.content.ComponentName a0, java.lang.String a1, android.os.UserHandle a2) {
    }

    public android.content.ComponentName getComponentName() {
        return null;
    }

    public java.lang.String getId() {
        return null;
    }

    public android.os.UserHandle getUserHandle() {
        return null;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
