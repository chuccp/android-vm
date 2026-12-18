package android.media;

/**
 * Guest 侧 android.media.PlaybackParams（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PlaybackParams implements android.os.Parcelable {

    public static final int AUDIO_FALLBACK_MODE_DEFAULT = 0;
    public static final int AUDIO_FALLBACK_MODE_FAIL = 2;
    public static final int AUDIO_FALLBACK_MODE_MUTE = 1;
    public static final android.os.Parcelable.Creator CREATOR = null;

    public PlaybackParams() {
    }

    public android.media.PlaybackParams allowDefaults() {
        return null;
    }

    public android.media.PlaybackParams setAudioFallbackMode(int a0) {
        return null;
    }

    public int getAudioFallbackMode() {
        return 0;
    }

    public android.media.PlaybackParams setPitch(float a0) {
        return null;
    }

    public float getPitch() {
        return 0.0f;
    }

    public android.media.PlaybackParams setSpeed(float a0) {
        return null;
    }

    public float getSpeed() {
        return 0.0f;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
