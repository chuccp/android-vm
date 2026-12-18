package android.media;

/**
 * Guest 侧 android.media.AudioDeviceCallback（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AudioDeviceCallback {

    public AudioDeviceCallback() {
    }

    public void onAudioDevicesAdded(android.media.AudioDeviceInfo[] a0) {
    }

    public void onAudioDevicesRemoved(android.media.AudioDeviceInfo[] a0) {
    }
}
