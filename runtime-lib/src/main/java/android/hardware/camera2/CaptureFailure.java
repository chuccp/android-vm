package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CaptureFailure（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CaptureFailure {

    public static final int REASON_ERROR = 0;
    public static final int REASON_FLUSHED = 1;

    public CaptureFailure() {
    }

    public android.hardware.camera2.CaptureRequest getRequest() {
        return null;
    }

    public long getFrameNumber() {
        return 0L;
    }

    public int getReason() {
        return 0;
    }

    public boolean wasImageCaptured() {
        return false;
    }

    public int getSequenceId() {
        return 0;
    }

    public java.lang.String getPhysicalCameraId() {
        return null;
    }
}
