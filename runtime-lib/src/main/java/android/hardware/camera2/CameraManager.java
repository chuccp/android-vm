package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CameraManager {

    public CameraManager() {
    }

    public java.lang.String[] getCameraIdList() {
        return new java.lang.String[0];
    }

    public java.util.Set getConcurrentCameraIds() {
        return null;
    }

    public boolean isConcurrentSessionConfigurationSupported(java.util.Map a0) {
        return false;
    }

    public void registerAvailabilityCallback(android.hardware.camera2.CameraManager.AvailabilityCallback a0, android.os.Handler a1) {
    }

    public void registerAvailabilityCallback(java.util.concurrent.Executor a0, android.hardware.camera2.CameraManager.AvailabilityCallback a1) {
    }

    public void unregisterAvailabilityCallback(android.hardware.camera2.CameraManager.AvailabilityCallback a0) {
    }

    public void registerTorchCallback(android.hardware.camera2.CameraManager.TorchCallback a0, android.os.Handler a1) {
    }

    public void registerTorchCallback(java.util.concurrent.Executor a0, android.hardware.camera2.CameraManager.TorchCallback a1) {
    }

    public void unregisterTorchCallback(android.hardware.camera2.CameraManager.TorchCallback a0) {
    }

    public android.hardware.camera2.CameraCharacteristics getCameraCharacteristics(java.lang.String a0) {
        return null;
    }

    public android.hardware.camera2.CameraExtensionCharacteristics getCameraExtensionCharacteristics(java.lang.String a0) {
        return null;
    }

    public android.hardware.camera2.CameraDevice.CameraDeviceSetup getCameraDeviceSetup(java.lang.String a0) {
        return null;
    }

    public boolean isCameraDeviceSetupSupported(java.lang.String a0) {
        return false;
    }

    public void openCamera(java.lang.String a0, android.hardware.camera2.CameraDevice.StateCallback a1, android.os.Handler a2) {
    }

    public void openCamera(java.lang.String a0, java.util.concurrent.Executor a1, android.hardware.camera2.CameraDevice.StateCallback a2) {
    }

    public void setTorchMode(java.lang.String a0, boolean a1) {
    }

    public void turnOnTorchWithStrengthLevel(java.lang.String a0, int a1) {
    }

    public int getTorchStrengthLevel(java.lang.String a0) {
        return 0;
    }

    public class AvailabilityCallback {

        public AvailabilityCallback() {
        }

        public void onCameraAvailable(java.lang.String a0) {
        }

        public void onCameraUnavailable(java.lang.String a0) {
        }

        public void onCameraAccessPrioritiesChanged() {
        }

        public void onPhysicalCameraAvailable(java.lang.String a0, java.lang.String a1) {
        }

        public void onPhysicalCameraUnavailable(java.lang.String a0, java.lang.String a1) {
        }
    }

    public class TorchCallback {

        public TorchCallback() {
        }

        public void onTorchModeUnavailable(java.lang.String a0) {
        }

        public void onTorchModeChanged(java.lang.String a0, boolean a1) {
        }

        public void onTorchStrengthLevelChanged(java.lang.String a0, int a1) {
        }
    }
}
