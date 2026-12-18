package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraCaptureSession（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CameraCaptureSession implements java.lang.AutoCloseable {

    public CameraCaptureSession() {
    }

    public android.hardware.camera2.CameraDevice getDevice() {
        return null;
    }

    public void prepare(android.view.Surface a0) {
    }

    public void finalizeOutputConfigurations(java.util.List a0) {
    }

    public int capture(android.hardware.camera2.CaptureRequest a0, android.hardware.camera2.CameraCaptureSession.CaptureCallback a1, android.os.Handler a2) {
        return 0;
    }

    public int captureSingleRequest(android.hardware.camera2.CaptureRequest a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraCaptureSession.CaptureCallback a2) {
        return 0;
    }

    public int captureBurst(java.util.List a0, android.hardware.camera2.CameraCaptureSession.CaptureCallback a1, android.os.Handler a2) {
        return 0;
    }

    public int captureBurstRequests(java.util.List a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraCaptureSession.CaptureCallback a2) {
        return 0;
    }

    public int setRepeatingRequest(android.hardware.camera2.CaptureRequest a0, android.hardware.camera2.CameraCaptureSession.CaptureCallback a1, android.os.Handler a2) {
        return 0;
    }

    public int setSingleRepeatingRequest(android.hardware.camera2.CaptureRequest a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraCaptureSession.CaptureCallback a2) {
        return 0;
    }

    public int setRepeatingBurst(java.util.List a0, android.hardware.camera2.CameraCaptureSession.CaptureCallback a1, android.os.Handler a2) {
        return 0;
    }

    public int setRepeatingBurstRequests(java.util.List a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraCaptureSession.CaptureCallback a2) {
        return 0;
    }

    public void stopRepeating() {
    }

    public void abortCaptures() {
    }

    public boolean isReprocessable() {
        return false;
    }

    public android.view.Surface getInputSurface() {
        return null;
    }

    public void updateOutputConfiguration(android.hardware.camera2.params.OutputConfiguration a0) {
    }

    public android.hardware.camera2.CameraOfflineSession switchToOffline(java.util.Collection a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraOfflineSession.CameraOfflineSessionCallback a2) {
        return null;
    }

    public boolean supportsOfflineProcessing(android.view.Surface a0) {
        return false;
    }

    public void close() {
    }

    public class CaptureCallback {

        public CaptureCallback() {
        }

        public void onCaptureStarted(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, long a2, long a3) {
        }

        public void onReadoutStarted(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, long a2, long a3) {
        }

        public void onCaptureProgressed(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, android.hardware.camera2.CaptureResult a2) {
        }

        public void onCaptureCompleted(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, android.hardware.camera2.TotalCaptureResult a2) {
        }

        public void onCaptureFailed(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, android.hardware.camera2.CaptureFailure a2) {
        }

        public void onCaptureSequenceCompleted(android.hardware.camera2.CameraCaptureSession a0, int a1, long a2) {
        }

        public void onCaptureSequenceAborted(android.hardware.camera2.CameraCaptureSession a0, int a1) {
        }

        public void onCaptureBufferLost(android.hardware.camera2.CameraCaptureSession a0, android.hardware.camera2.CaptureRequest a1, android.view.Surface a2, long a3) {
        }
    }

    public class StateCallback {

        public StateCallback() {
        }

        public void onConfigured(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onConfigureFailed(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onReady(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onActive(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onCaptureQueueEmpty(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onClosed(android.hardware.camera2.CameraCaptureSession a0) {
        }

        public void onSurfacePrepared(android.hardware.camera2.CameraCaptureSession a0, android.view.Surface a1) {
        }
    }
}
