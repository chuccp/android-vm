package android.hardware.usb;

/**
 * Guest 侧 android.hardware.usb.UsbInterface（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UsbInterface implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public UsbInterface() {
    }

    public int getId() {
        return 0;
    }

    public int getAlternateSetting() {
        return 0;
    }

    public java.lang.String getName() {
        return null;
    }

    public int getInterfaceClass() {
        return 0;
    }

    public int getInterfaceSubclass() {
        return 0;
    }

    public int getInterfaceProtocol() {
        return 0;
    }

    public int getEndpointCount() {
        return 0;
    }

    public android.hardware.usb.UsbEndpoint getEndpoint(int a0) {
        return null;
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
