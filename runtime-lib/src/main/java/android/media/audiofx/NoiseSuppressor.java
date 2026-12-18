package android.media.audiofx;

/**
 * Guest 侧 android.media.audiofx.NoiseSuppressor（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class NoiseSuppressor extends android.media.audiofx.AudioEffect {

    public NoiseSuppressor() {
    }

    public static boolean isAvailable() {
        return false;
    }

    public static android.media.audiofx.NoiseSuppressor create(int a0) {
        return null;
    }
}
