package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraAccessException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CameraAccessException extends android.util.AndroidException {

    public static final int CAMERA_DISABLED = 1;
    public static final int CAMERA_DISCONNECTED = 2;
    public static final int CAMERA_ERROR = 3;
    public static final int CAMERA_IN_USE = 4;
    public static final int MAX_CAMERAS_IN_USE = 5;

    public CameraAccessException(int a0) {
    }

    public CameraAccessException(int a0, java.lang.String a1) {
    }

    public CameraAccessException(int a0, java.lang.String a1, java.lang.Throwable a2) {
    }

    public CameraAccessException(int a0, java.lang.Throwable a1) {
    }

    public int getReason() {
        return 0;
    }
}
