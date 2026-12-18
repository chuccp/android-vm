package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.StreamConfigurationMap（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class StreamConfigurationMap {

    public StreamConfigurationMap() {
    }

    public int[] getOutputFormats() {
        return null;
    }

    public int[] getValidOutputFormatsForInput(int a0) {
        return null;
    }

    public int[] getInputFormats() {
        return null;
    }

    public android.util.Size[] getInputSizes(int a0) {
        return null;
    }

    public boolean isOutputSupportedFor(int a0) {
        return false;
    }

    public static boolean isOutputSupportedFor(java.lang.Class a0) {
        return false;
    }

    public boolean isOutputSupportedFor(android.view.Surface a0) {
        return false;
    }

    public android.util.Size[] getOutputSizes(java.lang.Class a0) {
        return null;
    }

    public android.util.Size[] getOutputSizes(int a0) {
        return null;
    }

    public android.util.Size[] getHighSpeedVideoSizes() {
        return null;
    }

    public android.util.Range[] getHighSpeedVideoFpsRangesFor(android.util.Size a0) {
        return null;
    }

    public android.util.Range[] getHighSpeedVideoFpsRanges() {
        return null;
    }

    public android.util.Size[] getHighSpeedVideoSizesFor(android.util.Range a0) {
        return null;
    }

    public android.util.Size[] getHighResolutionOutputSizes(int a0) {
        return null;
    }

    public long getOutputMinFrameDuration(int a0, android.util.Size a1) {
        return 0L;
    }

    public long getOutputMinFrameDuration(java.lang.Class a0, android.util.Size a1) {
        return 0L;
    }

    public long getOutputStallDuration(int a0, android.util.Size a1) {
        return 0L;
    }

    public long getOutputStallDuration(java.lang.Class a0, android.util.Size a1) {
        return 0L;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }
}
