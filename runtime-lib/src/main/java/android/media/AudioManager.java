package android.media;

/**
 * Guest 侧 android.media.AudioManager（lib owner，最小面）。
 *
 * <p>流类型常量与音量/铃声状态面；真实音频输出由宿主音频通道承接。
 * VideoView 等控件与直跑线夹具会取它，缺类会让整条线中断。
 */
public class AudioManager {

    public static final int STREAM_VOICE_CALL = 0;
    public static final int STREAM_SYSTEM = 1;
    public static final int STREAM_RING = 2;
    public static final int STREAM_MUSIC = 3;
    public static final int STREAM_ALARM = 4;
    public static final int STREAM_NOTIFICATION = 5;

    public static final int ADJUST_RAISE = 1;
    public static final int ADJUST_LOWER = -1;
    public static final int ADJUST_SAME = 0;

    public static final int RINGER_MODE_SILENT = 0;
    public static final int RINGER_MODE_VIBRATE = 1;
    public static final int RINGER_MODE_NORMAL = 2;

    public static final String ACTION_AUDIO_BECOMING_NOISY = "android.media.AUDIO_BECOMING_NOISY";

    public static final int AUDIOFOCUS_GAIN = 1;
    public static final int AUDIOFOCUS_GAIN_TRANSIENT = 2;
    public static final int AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK = 3;
    public static final int AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE = 4;
    public static final int AUDIOFOCUS_LOSS = -1;
    public static final int AUDIOFOCUS_LOSS_TRANSIENT = -2;
    public static final int AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK = -3;
    public static final int AUDIOFOCUS_REQUEST_GRANTED = 1;
    public static final int AUDIOFOCUS_REQUEST_FAILED = 0;
    public static final int AUDIOFOCUS_REQUEST_DELAYED = 2;

    public interface OnAudioFocusChangeListener {
        void onAudioFocusChange(int focusChange);
    }

    private int mMusicVolume = 8;
    private int mRingerMode = RINGER_MODE_NORMAL;

    public int getStreamVolume(int streamType) {
        return streamType == STREAM_MUSIC ? mMusicVolume : 0;
    }

    public int getStreamMaxVolume(int streamType) {
        return 15;
    }

    public void setStreamVolume(int streamType, int index, int flags) {
        if (streamType == STREAM_MUSIC) mMusicVolume = index;
    }

    public void adjustStreamVolume(int streamType, int direction, int flags) {
        if (streamType != STREAM_MUSIC) return;
        mMusicVolume += direction == ADJUST_RAISE ? 1 : (direction == ADJUST_LOWER ? -1 : 0);
        if (mMusicVolume < 0) mMusicVolume = 0;
        if (mMusicVolume > 15) mMusicVolume = 15;
    }

    public boolean isMusicActive() {
        return false;
    }

    public boolean isWiredHeadsetOn() {
        return false;
    }

    public boolean isSpeakerphoneOn() {
        return false;
    }

    public void setSpeakerphoneOn(boolean on) {
    }

    public int getRingerMode() {
        return mRingerMode;
    }

    public void setRingerMode(int ringerMode) {
        mRingerMode = ringerMode;
    }

    public int getMode() {
        return 0;
    }

    public void setMode(int mode) {
    }

    /** AOSP 同形：按方向枚举音频设备（VM 无真实音频后端时返回已登记的内建设备）。 */
    public AudioDeviceInfo[] getDevices(int flags) {
        return new AudioDeviceInfo[] {
            new AudioDeviceInfo(1, AudioDeviceInfo.TYPE_BUILTIN_SPEAKER, false, true, "speaker"),
            new AudioDeviceInfo(2, AudioDeviceInfo.TYPE_BUILTIN_MIC, true, false, "mic")
        };
    }

    public void registerAudioDeviceCallback(AudioDeviceCallback callback, android.os.Handler handler) {}
    public void unregisterAudioDeviceCallback(AudioDeviceCallback callback) {}

    public void requestAudioFocus(Object listener, int streamType, int durationHint) {
    }

    public void abandonAudioFocus(Object listener) {
    }

    public int requestAudioFocus(OnAudioFocusChangeListener listener, int streamType, int durationHint) {
        return AUDIOFOCUS_REQUEST_GRANTED;
    }

    public int abandonAudioFocus(OnAudioFocusChangeListener listener) {
        return AUDIOFOCUS_REQUEST_GRANTED;
    }

    public abstract static class AudioRecordingCallback {
        public void onRecordingConfigChanged(java.util.List<android.media.AudioRecordingConfiguration> a0) {
        }
    }

    public class AudioPlaybackCallback {


        public AudioPlaybackCallback() {
        }

        public void onPlaybackConfigChanged(java.util.List<android.media.AudioPlaybackConfiguration> a0) {
        }
    }
}
