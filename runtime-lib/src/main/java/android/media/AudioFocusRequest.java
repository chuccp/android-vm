package android.media;

/**
 * Guest 侧 android.media.AudioFocusRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class AudioFocusRequest {

    public AudioFocusRequest() {
    }

    public android.media.AudioAttributes getAudioAttributes() {
        return null;
    }

    public int getFocusGain() {
        return 0;
    }

    public boolean willPauseWhenDucked() {
        return false;
    }

    public boolean acceptsDelayedFocusGain() {
        return false;
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(int a0) {
        }

        public Builder(android.media.AudioFocusRequest a0) {
        }

        public android.media.AudioFocusRequest.Builder setFocusGain(int a0) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setOnAudioFocusChangeListener(android.media.AudioManager.OnAudioFocusChangeListener a0) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setOnAudioFocusChangeListener(android.media.AudioManager.OnAudioFocusChangeListener a0, android.os.Handler a1) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setAudioAttributes(android.media.AudioAttributes a0) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setWillPauseWhenDucked(boolean a0) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setAcceptsDelayedFocusGain(boolean a0) {
            return null;
        }

        public android.media.AudioFocusRequest.Builder setForceDucking(boolean a0) {
            return null;
        }

        public android.media.AudioFocusRequest build() {
            return null;
        }
    }
}
