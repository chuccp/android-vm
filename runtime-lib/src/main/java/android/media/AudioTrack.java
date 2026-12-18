package android.media;

/**
 * Guest 侧 android.media.AudioTrack（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AudioTrack implements android.media.AudioRouting {

    public static final int DUAL_MONO_MODE_LL = 2;
    public static final int DUAL_MONO_MODE_LR = 1;
    public static final int DUAL_MONO_MODE_OFF = 0;
    public static final int DUAL_MONO_MODE_RR = 3;
    public static final int ENCAPSULATION_METADATA_TYPE_DVB_AD_DESCRIPTOR = 2;
    public static final int ENCAPSULATION_METADATA_TYPE_FRAMEWORK_TUNER = 1;
    public static final int ENCAPSULATION_METADATA_TYPE_SUPPLEMENTARY_AUDIO_PLACEMENT = 3;
    public static final int ENCAPSULATION_MODE_ELEMENTARY_STREAM = 1;
    public static final int ENCAPSULATION_MODE_NONE = 0;
    public static final int ERROR = -1;
    public static final int ERROR_BAD_VALUE = -2;
    public static final int ERROR_DEAD_OBJECT = -6;
    public static final int ERROR_INVALID_OPERATION = -3;
    public static final int MODE_STATIC = 0;
    public static final int MODE_STREAM = 1;
    public static final int PERFORMANCE_MODE_LOW_LATENCY = 1;
    public static final int PERFORMANCE_MODE_NONE = 0;
    public static final int PERFORMANCE_MODE_POWER_SAVING = 2;
    public static final int PLAYSTATE_PAUSED = 2;
    public static final int PLAYSTATE_PLAYING = 3;
    public static final int PLAYSTATE_STOPPED = 1;
    public static final int STATE_INITIALIZED = 1;
    public static final int STATE_NO_STATIC_DATA = 2;
    public static final int STATE_UNINITIALIZED = 0;
    public static final int SUCCESS = 0;
    public static final int SUPPLEMENTARY_AUDIO_PLACEMENT_LEFT = 1;
    public static final int SUPPLEMENTARY_AUDIO_PLACEMENT_NORMAL = 0;
    public static final int SUPPLEMENTARY_AUDIO_PLACEMENT_RIGHT = 2;
    public static final int WRITE_BLOCKING = 0;
    public static final int WRITE_NON_BLOCKING = 1;

    public AudioTrack() {
    }

    public AudioTrack(int a0, int a1, int a2, int a3, int a4, int a5) {
    }

    public AudioTrack(int a0, int a1, int a2, int a3, int a4, int a5, int a6) {
    }

    public AudioTrack(android.media.AudioAttributes a0, android.media.AudioFormat a1, int a2, int a3, int a4) {
    }

    public void setOffloadDelayPadding(int a0, int a1) {
    }

    public int getOffloadDelay() {
        return 0;
    }

    public int getOffloadPadding() {
        return 0;
    }

    public void setOffloadEndOfStream() {
    }

    public boolean isOffloadedPlayback() {
        return false;
    }

    public static boolean isDirectPlaybackSupported(android.media.AudioFormat a0, android.media.AudioAttributes a1) {
        return false;
    }

    public boolean setAudioDescriptionMixLeveldB(float a0) {
        return false;
    }

    public float getAudioDescriptionMixLeveldB() {
        return 0.0f;
    }

    public boolean setDualMonoMode(int a0) {
        return false;
    }

    public int getDualMonoMode() {
        return 0;
    }

    public void release() {
    }

    public void finalize() {
    }

    public static float getMinVolume() {
        return 0.0f;
    }

    public static float getMaxVolume() {
        return 0.0f;
    }

    public int getSampleRate() {
        return 0;
    }

    public int getPlaybackRate() {
        return 0;
    }

    public android.media.PlaybackParams getPlaybackParams() {
        return null;
    }

    public android.media.AudioAttributes getAudioAttributes() {
        return null;
    }

    public int getAudioFormat() {
        return 0;
    }

    public int getStreamType() {
        return 0;
    }

    public int getChannelConfiguration() {
        return 0;
    }

    public android.media.AudioFormat getFormat() {
        return null;
    }

    public int getChannelCount() {
        return 0;
    }

    public int getState() {
        return 0;
    }

    public int getPlayState() {
        return 0;
    }

    public int getBufferSizeInFrames() {
        return 0;
    }

    public int setBufferSizeInFrames(int a0) {
        return 0;
    }

    public int getBufferCapacityInFrames() {
        return 0;
    }

    public int setStartThresholdInFrames(int a0) {
        return 0;
    }

    public int getStartThresholdInFrames() {
        return 0;
    }

    public int getNativeFrameCount() {
        return 0;
    }

    public int getNotificationMarkerPosition() {
        return 0;
    }

    public int getPositionNotificationPeriod() {
        return 0;
    }

    public int getPlaybackHeadPosition() {
        return 0;
    }

    public int getUnderrunCount() {
        return 0;
    }

    public int getPerformanceMode() {
        return 0;
    }

    public static int getNativeOutputSampleRate(int a0) {
        return 0;
    }

    public static int getMinBufferSize(int a0, int a1, int a2) {
        return 0;
    }

    public int getAudioSessionId() {
        return 0;
    }

    public boolean getTimestamp(android.media.AudioTimestamp a0) {
        return false;
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public void setPlaybackPositionUpdateListener(android.media.AudioTrack.OnPlaybackPositionUpdateListener a0) {
    }

    public void setPlaybackPositionUpdateListener(android.media.AudioTrack.OnPlaybackPositionUpdateListener a0, android.os.Handler a1) {
    }

    public int setStereoVolume(float a0, float a1) {
        return 0;
    }

    public int setVolume(float a0) {
        return 0;
    }

    public android.media.VolumeShaper createVolumeShaper(android.media.VolumeShaper.Configuration a0) {
        return null;
    }

    public int setPlaybackRate(int a0) {
        return 0;
    }

    public void setPlaybackParams(android.media.PlaybackParams a0) {
    }

    public int setNotificationMarkerPosition(int a0) {
        return 0;
    }

    public int setPositionNotificationPeriod(int a0) {
        return 0;
    }

    public int setPlaybackHeadPosition(int a0) {
        return 0;
    }

    public int setLoopPoints(int a0, int a1, int a2) {
        return 0;
    }

    public int setPresentation(android.media.AudioPresentation a0) {
        return 0;
    }

    public void setState(int a0) {
    }

    public void play() {
    }

    public void stop() {
    }

    public void pause() {
    }

    public void flush() {
    }

    public int write(byte[] a0, int a1, int a2) {
        return 0;
    }

    public int write(byte[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int write(short[] a0, int a1, int a2) {
        return 0;
    }

    public int write(short[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int write(float[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int write(java.nio.ByteBuffer a0, int a1, int a2) {
        return 0;
    }

    public int write(java.nio.ByteBuffer a0, int a1, int a2, long a3) {
        return 0;
    }

    public int reloadStaticData() {
        return 0;
    }

    public int attachAuxEffect(int a0) {
        return 0;
    }

    public int setAuxEffectSendLevel(float a0) {
        return 0;
    }

    public boolean setPreferredDevice(android.media.AudioDeviceInfo a0) {
        return false;
    }

    public android.media.AudioDeviceInfo getPreferredDevice() {
        return null;
    }

    public android.media.AudioDeviceInfo getRoutedDevice() {
        return null;
    }

    public void addOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0) {
    }

    public void addOnRoutingChangedListener(android.media.AudioTrack.OnRoutingChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnRoutingChangedListener(android.media.AudioTrack.OnRoutingChangedListener a0) {
    }

    public void addOnCodecFormatChangedListener(java.util.concurrent.Executor a0, android.media.AudioTrack.OnCodecFormatChangedListener a1) {
    }

    public void removeOnCodecFormatChangedListener(android.media.AudioTrack.OnCodecFormatChangedListener a0) {
    }

    public void registerStreamEventCallback(java.util.concurrent.Executor a0, android.media.AudioTrack.StreamEventCallback a1) {
    }

    public void unregisterStreamEventCallback(android.media.AudioTrack.StreamEventCallback a0) {
    }

    public void setLogSessionId(android.media.metrics.LogSessionId a0) {
    }

    public android.media.metrics.LogSessionId getLogSessionId() {
        return null;
    }

    public class Builder {

        public Builder() {
        }

        public android.media.AudioTrack.Builder setContext(android.content.Context a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setAudioAttributes(android.media.AudioAttributes a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setAudioFormat(android.media.AudioFormat a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setBufferSizeInBytes(int a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setEncapsulationMode(int a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setTransferMode(int a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setSessionId(int a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setPerformanceMode(int a0) {
            return null;
        }

        public android.media.AudioTrack.Builder setOffloadedPlayback(boolean a0) {
            return null;
        }

        public android.media.AudioTrack build() {
            return null;
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String CHANNELMASK = "android.media.audiorecord.channelmask";
        public static final java.lang.String CONTENTTYPE = "android.media.audiotrack.type";
        public static final java.lang.String SAMPLERATE = "android.media.audiorecord.samplerate";
        public static final java.lang.String STREAMTYPE = "android.media.audiotrack.streamtype";
        public static final java.lang.String USAGE = "android.media.audiotrack.usage";

        public MetricsConstants() {
        }
    }

    public interface OnCodecFormatChangedListener {

        default void onCodecFormatChanged(android.media.AudioTrack a0, android.media.AudioMetadataReadMap a1) {
        }
    }

    public interface OnPlaybackPositionUpdateListener {

        default void onMarkerReached(android.media.AudioTrack a0) {
        }

        default void onPeriodicNotification(android.media.AudioTrack a0) {
        }
    }

    public interface OnRoutingChangedListener extends android.media.AudioRouting.OnRoutingChangedListener {

        default void onRoutingChanged(android.media.AudioTrack a0) {
        }

        default void onRoutingChanged(android.media.AudioRouting a0) {
        }
    }

    public class StreamEventCallback {

        public StreamEventCallback() {
        }

        public void onTearDown(android.media.AudioTrack a0) {
        }

        public void onPresentationEnded(android.media.AudioTrack a0) {
        }

        public void onDataRequest(android.media.AudioTrack a0, int a1) {
        }
    }
}
