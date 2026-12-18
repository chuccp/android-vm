package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.TotalCaptureResult（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class TotalCaptureResult extends android.hardware.camera2.CaptureResult {

    public TotalCaptureResult() {
    }

    public java.util.List<android.hardware.camera2.CaptureResult> getPartialResults() {
        return null;
    }

    public java.util.Map<java.lang.String, android.hardware.camera2.CaptureResult> getPhysicalCameraResults() {
        return null;
    }

    public java.util.Map<java.lang.String, android.hardware.camera2.TotalCaptureResult> getPhysicalCameraTotalResults() {
        return null;
    }
}
