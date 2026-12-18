package android.hardware.usb;

/**
 * Guest 侧 android.hardware.usb.UsbManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UsbManager {

    public static final java.lang.String ACTION_USB_ACCESSORY_ATTACHED = "android.hardware.usb.action.USB_ACCESSORY_ATTACHED";
    public static final java.lang.String ACTION_USB_ACCESSORY_DETACHED = "android.hardware.usb.action.USB_ACCESSORY_DETACHED";
    public static final java.lang.String ACTION_USB_DEVICE_ATTACHED = "android.hardware.usb.action.USB_DEVICE_ATTACHED";
    public static final java.lang.String ACTION_USB_DEVICE_DETACHED = "android.hardware.usb.action.USB_DEVICE_DETACHED";
    public static final java.lang.String EXTRA_ACCESSORY = "accessory";
    public static final java.lang.String EXTRA_DEVICE = "device";
    public static final java.lang.String EXTRA_PERMISSION_GRANTED = "permission";

    public UsbManager() {
    }

    public java.util.HashMap getDeviceList() {
        return null;
    }

    public android.hardware.usb.UsbDeviceConnection openDevice(android.hardware.usb.UsbDevice a0) {
        return null;
    }

    public android.hardware.usb.UsbAccessory[] getAccessoryList() {
        return null;
    }

    public android.os.ParcelFileDescriptor openAccessory(android.hardware.usb.UsbAccessory a0) {
        return null;
    }

    public boolean hasPermission(android.hardware.usb.UsbDevice a0) {
        return false;
    }

    public boolean hasPermission(android.hardware.usb.UsbAccessory a0) {
        return false;
    }

    public void requestPermission(android.hardware.usb.UsbDevice a0, android.app.PendingIntent a1) {
    }

    public void requestPermission(android.hardware.usb.UsbAccessory a0, android.app.PendingIntent a1) {
    }
}
