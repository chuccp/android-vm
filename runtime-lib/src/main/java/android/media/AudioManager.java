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
    private static final java.util.concurrent.atomic.AtomicInteger sNextSessionId =
            new java.util.concurrent.atomic.AtomicInteger(1);

    /** API 21+：分配新的音频会话 ID（AOSP 语义：返回 >0 的唯一 ID；本 VM 无真实音频会话，仅发号）。 */
    public int generateAudioSessionId() {
        return sNextSessionId.getAndIncrement();
    }

    /** API 1+：查询某流是否静音（本 VM 无真实音频流，仅维护 mute 状态位）。 */
    private final java.util.HashMap<Integer, Boolean> mMuteStates = new java.util.HashMap<>();

    /** AOSP API 1+：蓝牙 SCO 是否开启（VM 无真实蓝牙音频通道）。 */
    public boolean isBluetoothScoOn() {
        return false;
    }

    /** AOSP API 1+：蓝牙 A2DP 是否开启（VM 无真实蓝牙音频通道）。 */
    public boolean isBluetoothA2dpOn() {
        return false;
    }

    public boolean isStreamMute(int streamType) {
        Boolean b = mMuteStates.get(streamType);
        return b != null && b;
    }

    /** API 28+：流最小音量（AOSP 语义：通常为 0）。 */
    public void setStreamMute(int streamType, boolean mute) {
        mMuteStates.put(streamType, mute);
    }

    public int getStreamMinVolume(int streamType) {
        return 0;
    }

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

    /** API 32+：返回空间音频控制器；本 VM 无空间音频硬件，形态对象恒可用但能力为 false。 */
    public Spatializer getSpatializer() {
        return new Spatializer();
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

    /**
     * API 31+：按音频属性查询匹配的输出设备（VM 无真实音频路由，返回空列表）。
     * 调用方（音频路由观察/播放设备选择）以空列表作为“无匹配设备”的正常语义。
     */
    public java.util.List<android.media.AudioDeviceAttributes> getAudioDevicesForAttributes(
            android.media.AudioAttributes attributes) {
        return new java.util.ArrayList<android.media.AudioDeviceAttributes>();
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

    public void registerAudioRecordingCallback(AudioRecordingCallback callback, android.os.Handler handler) {
    }

    public void unregisterAudioRecordingCallback(AudioRecordingCallback callback) {
    }

    public void registerAudioPlaybackCallback(AudioPlaybackCallback callback, android.os.Handler handler) {
    }

    public void unregisterAudioPlaybackCallback(AudioPlaybackCallback callback) {
    }

    public java.util.List<android.media.AudioRecordingConfiguration> getActiveRecordingConfigurations() {
        return new java.util.ArrayList<android.media.AudioRecordingConfiguration>();
    }


    public class AudioPlaybackCallback {


        public AudioPlaybackCallback() {
        }

        public void onPlaybackConfigChanged(java.util.List<android.media.AudioPlaybackConfiguration> a0) {
        }
    }
}
