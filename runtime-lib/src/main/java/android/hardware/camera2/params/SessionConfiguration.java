package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.SessionConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class SessionConfiguration implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int SESSION_HIGH_SPEED = 1;
    public static final int SESSION_REGULAR = 0;

    public SessionConfiguration() {
    }

    public SessionConfiguration(int a0, java.util.List a1, java.util.concurrent.Executor a2, android.hardware.camera2.CameraCaptureSession.StateCallback a3) {
    }

    public SessionConfiguration(int a0, java.util.List a1) {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public int getSessionType() {
        return 0;
    }

    public java.util.List getOutputConfigurations() {
        return null;
    }

    public android.hardware.camera2.CameraCaptureSession.StateCallback getStateCallback() {
        return null;
    }

    public java.util.concurrent.Executor getExecutor() {
        return null;
    }

    public void setInputConfiguration(android.hardware.camera2.params.InputConfiguration a0) {
    }

    public android.hardware.camera2.params.InputConfiguration getInputConfiguration() {
        return null;
    }

    public void setSessionParameters(android.hardware.camera2.CaptureRequest a0) {
    }

    public android.hardware.camera2.CaptureRequest getSessionParameters() {
        return null;
    }

    public void setColorSpace(android.graphics.ColorSpace.Named a0) {
    }

    public void clearColorSpace() {
    }

    public android.graphics.ColorSpace getColorSpace() {
        return null;
    }

    public void setStateCallback(java.util.concurrent.Executor a0, android.hardware.camera2.CameraCaptureSession.StateCallback a1) {
    }
}
