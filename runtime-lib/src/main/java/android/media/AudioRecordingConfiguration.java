package android.media;

/**
 * Guest 侧 android.media.AudioRecordingConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class AudioRecordingConfiguration implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public AudioRecordingConfiguration() {
    }

    public int getClientAudioSource() {
        return 0;
    }

    public int getClientAudioSessionId() {
        return 0;
    }

    public android.media.AudioFormat getFormat() {
        return null;
    }

    public android.media.AudioFormat getClientFormat() {
        return null;
    }

    public android.media.AudioDeviceInfo getAudioDevice() {
        return null;
    }

    public boolean isClientSilenced() {
        return false;
    }

    public int getAudioSource() {
        return 0;
    }

    public java.util.List getClientEffects() {
        return null;
    }

    public java.util.List getEffects() {
        return null;
    }

    public int hashCode() {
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
}
