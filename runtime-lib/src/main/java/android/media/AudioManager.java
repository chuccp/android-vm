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
    public static final String ACTION_HEADSET_PLUG = "android.intent.action.HEADSET_PLUG";
    public static final String ACTION_SCO_AUDIO_STATE_UPDATED =
            "android.media.ACTION_SCO_AUDIO_STATE_UPDATED";

    public static final int GET_DEVICES_INPUTS = 0x0001;
    public static final int GET_DEVICES_OUTPUTS = 0x0002;
    public static final int GET_DEVICES_ALL = 0x0003;

    public static final int MODE_NORMAL = 0;
    public static final int MODE_RINGTONE = 1;
    public static final int MODE_IN_CALL = 2;
    public static final int MODE_IN_COMMUNICATION = 3;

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

    /** API 31+：音频模式（MODE_NORMAL/MODE_IN_COMMUNICATION 等）变化回调。 */
    public interface OnModeChangedListener {
        void onModeChanged(int mode);
    }

    private static final class ModeListenerRegistration {
        final java.util.concurrent.Executor executor;
        final OnModeChangedListener listener;

        ModeListenerRegistration(java.util.concurrent.Executor executor,
                                 OnModeChangedListener listener) {
            this.executor = executor;
            this.listener = listener;
        }
    }

    private final java.util.ArrayList<ModeListenerRegistration> mModeListeners =
            new java.util.ArrayList<>();
    private int mMode = MODE_NORMAL;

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

    private boolean mScoRequested;

    private static String snapshotString(String key) {
        try {
            return android.content.VmContext.hostSnapshotString(key);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static int snapshotInt(String key, int fallback) {
        try {
            return android.content.VmContext.hostSnapshotInt(key, fallback);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    /** AOSP API 1+：蓝牙 SCO 是否开启（宿主音频路由投影）。 */
    public boolean isBluetoothScoOn() {
        if (snapshotInt("audio.bluetoothScoOn", 0) != 0) return true;
        return mScoRequested;
    }

    /** AOSP API 1+：蓝牙 A2DP 是否开启（宿主蓝牙耳机/音箱连接态投影）。 */
    public boolean isBluetoothA2dpOn() {
        int on = snapshotInt("audio.bluetoothA2dpOn", -1);
        if (on >= 0) return on != 0;
        return snapshotInt("bluetooth.a2dpState", 0) == 2;
    }

    public boolean isBluetoothScoAvailableOffCall() {
        return isBluetoothScoOn()
                || snapshotInt("bluetooth.headsetState", 0) == 2
                || snapshotInt("bluetooth.a2dpState", 0) == 2;
    }

    public void startBluetoothSco() {
        mScoRequested = true;
    }

    public void stopBluetoothSco() {
        mScoRequested = false;
    }

    public void setBluetoothScoOn(boolean on) {
        mScoRequested = on;
    }

    /** AOSP API 17+：读取音频系统属性（未知属性返回 null）。 */
    public String getProperty(String key) {
        if (key == null) return null;
        String value = snapshotString("audio.prop." + key);
        if (value != null) return value;
        switch (key) {
            case "audio.max_music_volume":
            case "audio.max_ring_volume":
            case "audio.max_alarm_volume":
                return String.valueOf(getStreamMaxVolume(STREAM_MUSIC));
            case "audio.safemedia.force":
                return "false";
            default:
                return null;
        }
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
        return snapshotInt("audio.musicActive", 0) != 0;
    }

    public boolean isWiredHeadsetOn() {
        return snapshotInt("audio.wiredHeadsetOn", 0) != 0;
    }

    public boolean isSpeakerphoneOn() {
        return snapshotInt("audio.speakerphoneOn", 0) != 0;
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
        return mMode;
    }

    public void setMode(int mode) {
        java.util.ArrayList<ModeListenerRegistration> snapshot;
        synchronized (mModeListeners) {
            if (mMode == mode) return;
            mMode = mode;
            snapshot = new java.util.ArrayList<>(mModeListeners);
        }
        for (final ModeListenerRegistration registration : snapshot) {
            if (registration.listener == null) continue;
            if (registration.executor != null) {
                registration.executor.execute(() -> {
                    if (registration.listener != null) {
                        registration.listener.onModeChanged(mode);
                    }
                });
            } else {
                registration.listener.onModeChanged(mode);
            }
        }
    }

    /** API 31+：注册音频模式变化监听（AOSP 语义：先立即回调一次当前模式）。 */
    public void addOnModeChangedListener(java.util.concurrent.Executor executor,
                                         OnModeChangedListener listener) {
        if (executor == null || listener == null) return;
        synchronized (mModeListeners) {
            mModeListeners.add(new ModeListenerRegistration(executor, listener));
        }
        final int current = getMode();
        executor.execute(() -> listener.onModeChanged(current));
    }

    public void removeOnModeChangedListener(OnModeChangedListener listener) {
        if (listener == null) return;
        synchronized (mModeListeners) {
            for (int i = mModeListeners.size() - 1; i >= 0; i--) {
                if (mModeListeners.get(i).listener == listener) {
                    mModeListeners.remove(i);
                }
            }
        }
    }

    private static AudioDeviceInfo[] parseHostDevices(String raw) {
        java.util.ArrayList<AudioDeviceInfo> out = new java.util.ArrayList<>();
        if (raw == null || raw.isEmpty()) return out.toArray(new AudioDeviceInfo[0]);
        for (String item : raw.split(";")) {
            if (item.isEmpty()) continue;
            String[] parts = item.split("\\|", -1);
            if (parts.length < 6) continue;
            try {
                int id = Integer.parseInt(parts[0]);
                int type = Integer.parseInt(parts[1]);
                boolean source = "1".equals(parts[2]);
                boolean sink = "1".equals(parts[3]);
                out.add(new AudioDeviceInfo(id, type, source, sink, parts[4], parts[5]));
            } catch (Throwable ignored) {
            }
        }
        return out.toArray(new AudioDeviceInfo[0]);
    }

    /**
     * AOSP 同形：按方向枚举音频设备。设备表来自宿主 AudioManager.getDevices
     * （含蓝牙 A2DP/SCO 耳机、有线耳机、内置扬声器/麦克风）；宿主尚未提供
     * 快照时退回内置扬声器 + 麦克风。
     */
    public AudioDeviceInfo[] getDevices(int flags) {
        AudioDeviceInfo[] host = parseHostDevices(snapshotString("audio.devices"));
        if (host.length == 0) {
            host = new AudioDeviceInfo[] {
                new AudioDeviceInfo(1, AudioDeviceInfo.TYPE_BUILTIN_SPEAKER, false, true, "speaker"),
                new AudioDeviceInfo(2, AudioDeviceInfo.TYPE_BUILTIN_MIC, true, false, "mic")
            };
        }
        int mode = flags == 0 ? GET_DEVICES_ALL : flags;
        java.util.ArrayList<AudioDeviceInfo> out = new java.util.ArrayList<>();
        for (AudioDeviceInfo d : host) {
            if ((d.isSource() && (mode & GET_DEVICES_INPUTS) != 0)
                    || (d.isSink() && (mode & GET_DEVICES_OUTPUTS) != 0)) {
                out.add(d);
            }
        }
        return out.toArray(new AudioDeviceInfo[0]);
    }

    /**
     * API 31+：按音频属性查询匹配的输出设备（当前返回宿主投影的全部输出设备）。
     */
    public java.util.List<android.media.AudioDeviceAttributes> getAudioDevicesForAttributes(
            android.media.AudioAttributes attributes) {
        java.util.ArrayList<android.media.AudioDeviceAttributes> out =
                new java.util.ArrayList<>();
        for (AudioDeviceInfo d : getDevices(GET_DEVICES_OUTPUTS)) {
            out.add(new android.media.AudioDeviceAttributes(
                    android.media.AudioDeviceAttributes.ROLE_OUTPUT, d.getType(),
                    String.valueOf(d.getProductName()), d.getAddress()));
        }
        return out;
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

    public int requestAudioFocus(AudioFocusRequest request) {
        return AUDIOFOCUS_REQUEST_GRANTED;
    }

    public int abandonAudioFocusRequest(AudioFocusRequest request) {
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
