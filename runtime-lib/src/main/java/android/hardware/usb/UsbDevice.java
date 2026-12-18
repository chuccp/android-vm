package android.hardware.usb;

/**
 * Guest 侧 android.hardware.usb.UsbDevice（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UsbDevice implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public UsbDevice() {
    }

    public java.lang.String getDeviceName() {
        return null;
    }

    public java.lang.String getManufacturerName() {
        return null;
    }

    public java.lang.String getProductName() {
        return null;
    }

    public java.lang.String getVersion() {
        return null;
    }

    public java.lang.String getSerialNumber() {
        return null;
    }

    public int getDeviceId() {
        return 0;
    }

    public int getVendorId() {
        return 0;
    }

    public int getProductId() {
        return 0;
    }

    public int getDeviceClass() {
        return 0;
    }

    public int getDeviceSubclass() {
        return 0;
    }

    public int getDeviceProtocol() {
        return 0;
    }

    public int getConfigurationCount() {
        return 0;
    }

    public android.hardware.usb.UsbConfiguration getConfiguration(int a0) {
        return null;
    }

    public int getInterfaceCount() {
        return 0;
    }

    public android.hardware.usb.UsbInterface getInterface(int a0) {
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

    public static int getDeviceId(java.lang.String a0) {
        return 0;
    }

    public static java.lang.String getDeviceName(int a0) {
        return null;
    }
}
