package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraDevice（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CameraDevice implements java.lang.AutoCloseable {

    public static final int AUDIO_RESTRICTION_NONE = 0;
    public static final int AUDIO_RESTRICTION_VIBRATION = 1;
    public static final int AUDIO_RESTRICTION_VIBRATION_SOUND = 3;
    public static final int TEMPLATE_MANUAL = 6;
    public static final int TEMPLATE_PREVIEW = 1;
    public static final int TEMPLATE_RECORD = 3;
    public static final int TEMPLATE_STILL_CAPTURE = 2;
    public static final int TEMPLATE_VIDEO_SNAPSHOT = 4;
    public static final int TEMPLATE_ZERO_SHUTTER_LAG = 5;

    public CameraDevice() {
    }

    public java.lang.String getId() {
        return null;
    }

    public void createCaptureSession(java.util.List a0, android.hardware.camera2.CameraCaptureSession.StateCallback a1, android.os.Handler a2) {
    }

    public void createCaptureSessionByOutputConfigurations(java.util.List a0, android.hardware.camera2.CameraCaptureSession.StateCallback a1, android.os.Handler a2) {
    }

    public void createReprocessableCaptureSession(android.hardware.camera2.params.InputConfiguration a0, java.util.List a1, android.hardware.camera2.CameraCaptureSession.StateCallback a2, android.os.Handler a3) {
    }

    public void createReprocessableCaptureSessionByConfigurations(android.hardware.camera2.params.InputConfiguration a0, java.util.List a1, android.hardware.camera2.CameraCaptureSession.StateCallback a2, android.os.Handler a3) {
    }

    public void createConstrainedHighSpeedCaptureSession(java.util.List a0, android.hardware.camera2.CameraCaptureSession.StateCallback a1, android.os.Handler a2) {
    }

    public void createExtensionSession(android.hardware.camera2.params.ExtensionSessionConfiguration a0) {
    }

    public void createCaptureSession(android.hardware.camera2.params.SessionConfiguration a0) {
    }

    public android.hardware.camera2.CaptureRequest.Builder createCaptureRequest(int a0) {
        return null;
    }

    public android.hardware.camera2.CaptureRequest.Builder createCaptureRequest(int a0, java.util.Set a1) {
        return null;
    }

    public android.hardware.camera2.CaptureRequest.Builder createReprocessCaptureRequest(android.hardware.camera2.TotalCaptureResult a0) {
        return null;
    }

    public void close() {
    }

    public boolean isSessionConfigurationSupported(android.hardware.camera2.params.SessionConfiguration a0) {
        return false;
    }

    public void setCameraAudioRestriction(int a0) {
    }

    public int getCameraAudioRestriction() {
        return 0;
    }

    public class CameraDeviceSetup {

        public CameraDeviceSetup() {
        }

        public android.hardware.camera2.CaptureRequest.Builder createCaptureRequest(int a0) {
            return null;
        }

        public boolean isSessionConfigurationSupported(android.hardware.camera2.params.SessionConfiguration a0) {
            return false;
        }

        public android.hardware.camera2.CameraCharacteristics getSessionCharacteristics(android.hardware.camera2.params.SessionConfiguration a0) {
            return null;
        }

        public void openCamera(java.util.concurrent.Executor a0, android.hardware.camera2.CameraDevice.StateCallback a1) {
        }

        public java.lang.String getId() {
            return null;
        }
    }

    public class StateCallback {

        public static final int ERROR_CAMERA_DEVICE = 4;
        public static final int ERROR_CAMERA_DISABLED = 3;
        public static final int ERROR_CAMERA_IN_USE = 1;
        public static final int ERROR_CAMERA_SERVICE = 5;
        public static final int ERROR_MAX_CAMERAS_IN_USE = 2;

        public StateCallback() {
        }

        public void onOpened(android.hardware.camera2.CameraDevice a0) {
        }

        public void onClosed(android.hardware.camera2.CameraDevice a0) {
        }

        public void onDisconnected(android.hardware.camera2.CameraDevice a0) {
        }

        public void onError(android.hardware.camera2.CameraDevice a0, int a1) {
        }
    }
}
