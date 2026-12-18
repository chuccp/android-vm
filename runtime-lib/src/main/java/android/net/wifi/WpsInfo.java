package android.net.wifi;

/**
 * Guest 侧 android.net.wifi.WpsInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WpsInfo implements android.os.Parcelable {

    public java.lang.String BSSID = null;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int DISPLAY = 1;
    public static final int INVALID = 4;
    public static final int KEYPAD = 2;
    public static final int LABEL = 3;
    public static final int PBC = 0;
    public java.lang.String pin = null;
    public int setup = 0;

    public WpsInfo() {
    }

    public WpsInfo(android.net.wifi.WpsInfo a0) {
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
