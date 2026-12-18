package android.media;

/**
 * Guest 侧 android.media.AudioRouting（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface AudioRouting {

    default boolean setPreferredDevice(android.media.AudioDeviceInfo a0) {
        return false;
    }

    default android.media.AudioDeviceInfo getPreferredDevice() {
        return null;
    }

    default android.media.AudioDeviceInfo getRoutedDevice() {
        return null;
    }

    default void addOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0, android.os.Handler a1) {
    }

    default void removeOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0) {
    }

    public interface OnRoutingChangedListener {

        default void onRoutingChanged(android.media.AudioRouting a0) {
        }
    }
}
