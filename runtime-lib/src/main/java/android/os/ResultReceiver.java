package android.os;

/**
 * Guest 侧 android.os.ResultReceiver（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ResultReceiver implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public ResultReceiver() {
    }

    public ResultReceiver(android.os.Handler a0) {
    }

    public void send(int a0, android.os.Bundle a1) {
    }

    public void onReceiveResult(int a0, android.os.Bundle a1) {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
