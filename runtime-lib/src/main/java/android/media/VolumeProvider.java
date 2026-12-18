package android.media;

/**
 * Guest 侧 android.media.VolumeProvider（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class VolumeProvider {

    public static final int VOLUME_CONTROL_ABSOLUTE = 2;
    public static final int VOLUME_CONTROL_FIXED = 0;
    public static final int VOLUME_CONTROL_RELATIVE = 1;

    public VolumeProvider() {
    }

    public VolumeProvider(int a0, int a1, int a2) {
    }

    public VolumeProvider(int a0, int a1, int a2, java.lang.String a3) {
    }

    public int getVolumeControl() {
        return 0;
    }

    public int getMaxVolume() {
        return 0;
    }

    public int getCurrentVolume() {
        return 0;
    }

    public void setCurrentVolume(int a0) {
    }

    public java.lang.String getVolumeControlId() {
        return null;
    }

    public void onSetVolumeTo(int a0) {
    }

    public void onAdjustVolume(int a0) {
    }
}
