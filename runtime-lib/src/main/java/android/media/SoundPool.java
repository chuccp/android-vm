package android.media;

/**
 * Guest 侧 android.media.SoundPool（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SoundPool {

    public SoundPool() {
    }

    public SoundPool(int a0, int a1, int a2) {
    }

    public void release() {
    }

    public void finalize() {
    }

    public int load(java.lang.String a0, int a1) {
        return 0;
    }

    public int load(android.content.Context a0, int a1, int a2) {
        return 0;
    }

    public int load(android.content.res.AssetFileDescriptor a0, int a1) {
        return 0;
    }

    public int load(java.io.FileDescriptor a0, long a1, long a2, int a3) {
        return 0;
    }

    public boolean unload(int a0) {
        return false;
    }

    public int play(int a0, float a1, float a2, int a3, int a4, float a5) {
        return 0;
    }

    public void pause(int a0) {
    }

    public void resume(int a0) {
    }

    public void autoPause() {
    }

    public void autoResume() {
    }

    public void stop(int a0) {
    }

    public void setVolume(int a0, float a1, float a2) {
    }

    public void setPriority(int a0, int a1) {
    }

    public void setLoop(int a0, int a1) {
    }

    public void setRate(int a0, float a1) {
    }

    public void setOnLoadCompleteListener(android.media.SoundPool.OnLoadCompleteListener a0) {
    }

    public class Builder {

        public Builder() {
        }

        public android.media.SoundPool.Builder setMaxStreams(int a0) {
            return null;
        }

        public android.media.SoundPool.Builder setAudioAttributes(android.media.AudioAttributes a0) {
            return null;
        }

        public android.media.SoundPool.Builder setAudioSessionId(int a0) {
            return null;
        }

        public android.media.SoundPool.Builder setContext(android.content.Context a0) {
            return null;
        }

        public android.media.SoundPool build() {
            return null;
        }
    }

    public interface OnLoadCompleteListener {

        default void onLoadComplete(android.media.SoundPool a0, int a1, int a2) {
        }
    }
}
