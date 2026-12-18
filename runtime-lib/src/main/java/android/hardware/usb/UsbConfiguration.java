package android.hardware.usb;

/**
 * Guest 侧 android.hardware.usb.UsbConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UsbConfiguration implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public UsbConfiguration() {
    }

    public int getId() {
        return 0;
    }

    public java.lang.String getName() {
        return null;
    }

    public boolean isSelfPowered() {
        return false;
    }

    public boolean isRemoteWakeup() {
        return false;
    }

    public int getMaxPower() {
        return 0;
    }

    public int getInterfaceCount() {
        return 0;
    }

    public android.hardware.usb.UsbInterface getInterface(int a0) {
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
