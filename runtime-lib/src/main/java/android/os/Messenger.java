package android.os;

/**
 * Guest 侧 android.os.Messenger（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Messenger implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public Messenger() {
    }

    public Messenger(android.os.Handler a0) {
    }

    public Messenger(android.os.IBinder a0) {
    }

    public void send(android.os.Message a0) {
    }

    public android.os.IBinder getBinder() {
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

    public static void writeMessengerOrNullToParcel(android.os.Messenger a0, android.os.Parcel a1) {
    }

    public static android.os.Messenger readMessengerOrNullFromParcel(android.os.Parcel a0) {
        return null;
    }
}
