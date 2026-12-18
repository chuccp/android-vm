package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.OutputConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class OutputConfiguration implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int MIRROR_MODE_AUTO = 0;
    public static final int MIRROR_MODE_H = 2;
    public static final int MIRROR_MODE_NONE = 1;
    public static final int MIRROR_MODE_V = 3;
    public static final int SURFACE_GROUP_ID_NONE = -1;
    public static final int TIMESTAMP_BASE_CHOREOGRAPHER_SYNCED = 4;
    public static final int TIMESTAMP_BASE_DEFAULT = 0;
    public static final int TIMESTAMP_BASE_MONOTONIC = 2;
    public static final int TIMESTAMP_BASE_REALTIME = 3;
    public static final int TIMESTAMP_BASE_SENSOR = 1;

    public OutputConfiguration() {
    }

    public OutputConfiguration(android.view.Surface a0) {
    }

    public OutputConfiguration(int a0, android.view.Surface a1) {
    }

    public OutputConfiguration(android.util.Size a0, java.lang.Class a1) {
    }

    public OutputConfiguration(int a0, android.util.Size a1) {
    }

    public OutputConfiguration(int a0, int a1, android.util.Size a2) {
    }

    public OutputConfiguration(int a0, android.util.Size a1, long a2) {
    }

    public OutputConfiguration(int a0, int a1, android.util.Size a2, long a3) {
    }

    public void setDynamicRangeProfile(long a0) {
    }

    public long getDynamicRangeProfile() {
        return 0L;
    }

    public static java.util.Collection createInstancesForMultiResolutionOutput(android.hardware.camera2.MultiResolutionImageReader a0) {
        return null;
    }

    public static java.util.List createInstancesForMultiResolutionOutput(java.util.Collection a0, int a1) {
        return null;
    }

    public static void setSurfacesForMultiResolutionOutput(java.util.Collection a0, android.hardware.camera2.MultiResolutionImageReader a1) {
    }

    public void enableSurfaceSharing() {
    }

    public void setPhysicalCameraId(java.lang.String a0) {
    }

    public void addSensorPixelModeUsed(int a0) {
    }

    public void removeSensorPixelModeUsed(int a0) {
    }

    public void addSurface(android.view.Surface a0) {
    }

    public void removeSurface(android.view.Surface a0) {
    }

    public void setStreamUseCase(long a0) {
    }

    public long getStreamUseCase() {
        return 0L;
    }

    public void setTimestampBase(int a0) {
    }

    public int getTimestampBase() {
        return 0;
    }

    public void setMirrorMode(int a0) {
    }

    public int getMirrorMode() {
        return 0;
    }

    public void setReadoutTimestampEnabled(boolean a0) {
    }

    public boolean isReadoutTimestampEnabled() {
        return false;
    }

    public int getMaxSharedSurfaceCount() {
        return 0;
    }

    public android.view.Surface getSurface() {
        return null;
    }

    public java.util.List getSurfaces() {
        return null;
    }

    public int getSurfaceGroupId() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }
}
