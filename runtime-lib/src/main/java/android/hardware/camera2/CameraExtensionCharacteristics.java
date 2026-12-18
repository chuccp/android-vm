package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraExtensionCharacteristics（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CameraExtensionCharacteristics {

    public static final int EXTENSION_AUTOMATIC = 0;
    public static final int EXTENSION_BEAUTY = 1;
    public static final int EXTENSION_BOKEH = 2;
    public static final int EXTENSION_FACE_RETOUCH = 1;
    public static final int EXTENSION_HDR = 3;
    public static final int EXTENSION_NIGHT = 4;

    public CameraExtensionCharacteristics() {
    }

    public java.util.List getSupportedExtensions() {
        return null;
    }

    public java.lang.Object get(int a0, android.hardware.camera2.CameraCharacteristics.Key a1) {
        return null;
    }

    public java.util.Set getKeys(int a0) {
        return null;
    }

    public boolean isPostviewAvailable(int a0) {
        return false;
    }

    public java.util.List getPostviewSupportedSizes(int a0, android.util.Size a1, int a2) {
        return null;
    }

    public java.util.List getExtensionSupportedSizes(int a0, java.lang.Class a1) {
        return null;
    }

    public java.util.List getExtensionSupportedSizes(int a0, int a1) {
        return null;
    }

    public android.util.Range getEstimatedCaptureLatencyRangeMillis(int a0, android.util.Size a1, int a2) {
        return null;
    }

    public boolean isCaptureProcessProgressAvailable(int a0) {
        return false;
    }

    public java.util.Set getAvailableCaptureRequestKeys(int a0) {
        return null;
    }

    public java.util.Set getAvailableCaptureResultKeys(int a0) {
        return null;
    }
}
