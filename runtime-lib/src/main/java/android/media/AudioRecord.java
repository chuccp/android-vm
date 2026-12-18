package android.media;

/**
 * Guest 侧 android.media.AudioRecord（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AudioRecord implements android.media.AudioRouting {

    public static final int ERROR = -1;
    public static final int ERROR_BAD_VALUE = -2;
    public static final int ERROR_DEAD_OBJECT = -6;
    public static final int ERROR_INVALID_OPERATION = -3;
    public static final int READ_BLOCKING = 0;
    public static final int READ_NON_BLOCKING = 1;
    public static final int RECORDSTATE_RECORDING = 3;
    public static final int RECORDSTATE_STOPPED = 1;
    public static final int STATE_INITIALIZED = 1;
    public static final int STATE_UNINITIALIZED = 0;
    public static final int SUCCESS = 0;

    public AudioRecord() {
    }

    public AudioRecord(int a0, int a1, int a2, int a3, int a4) {
    }

    public void release() {
    }

    public void finalize() {
    }

    public int getSampleRate() {
        return 0;
    }

    public int getAudioSource() {
        return 0;
    }

    public int getAudioFormat() {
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

    public int getRecordingState() {
        return 0;
    }

    public int getBufferSizeInFrames() {
        return 0;
    }

    public int getNotificationMarkerPosition() {
        return 0;
    }

    public int getPositionNotificationPeriod() {
        return 0;
    }

    public int getTimestamp(android.media.AudioTimestamp a0, int a1) {
        return 0;
    }

    public static int getMinBufferSize(int a0, int a1, int a2) {
        return 0;
    }

    public int getAudioSessionId() {
        return 0;
    }

    public boolean isPrivacySensitive() {
        return false;
    }

    public void startRecording() {
    }

    public void startRecording(android.media.MediaSyncEvent a0) {
    }

    public void stop() {
    }

    public int read(byte[] a0, int a1, int a2) {
        return 0;
    }

    public int read(byte[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int read(short[] a0, int a1, int a2) {
        return 0;
    }

    public int read(short[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int read(float[] a0, int a1, int a2, int a3) {
        return 0;
    }

    public int read(java.nio.ByteBuffer a0, int a1) {
        return 0;
    }

    public int read(java.nio.ByteBuffer a0, int a1, int a2) {
        return 0;
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public void setRecordPositionUpdateListener(android.media.AudioRecord.OnRecordPositionUpdateListener a0) {
    }

    public void setRecordPositionUpdateListener(android.media.AudioRecord.OnRecordPositionUpdateListener a0, android.os.Handler a1) {
    }

    public int setNotificationMarkerPosition(int a0) {
        return 0;
    }

    public android.media.AudioDeviceInfo getRoutedDevice() {
        return null;
    }

    public void addOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener a0) {
    }

    public void addOnRoutingChangedListener(android.media.AudioRecord.OnRoutingChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnRoutingChangedListener(android.media.AudioRecord.OnRoutingChangedListener a0) {
    }

    public int setPositionNotificationPeriod(int a0) {
        return 0;
    }

    public boolean setPreferredDevice(android.media.AudioDeviceInfo a0) {
        return false;
    }

    public android.media.AudioDeviceInfo getPreferredDevice() {
        return null;
    }

    public java.util.List getActiveMicrophones() {
        return null;
    }

    public void registerAudioRecordingCallback(java.util.concurrent.Executor a0, android.media.AudioManager.AudioRecordingCallback a1) {
    }

    public void unregisterAudioRecordingCallback(android.media.AudioManager.AudioRecordingCallback a0) {
    }

    public android.media.AudioRecordingConfiguration getActiveRecordingConfiguration() {
        return null;
    }

    public boolean setPreferredMicrophoneDirection(int a0) {
        return false;
    }

    public boolean setPreferredMicrophoneFieldDimension(float a0) {
        return false;
    }

    public void setLogSessionId(android.media.metrics.LogSessionId a0) {
    }

    public android.media.metrics.LogSessionId getLogSessionId() {
        return null;
    }

    public class Builder {

        public Builder() {
        }

        public android.media.AudioRecord.Builder setAudioSource(int a0) {
            return null;
        }

        public android.media.AudioRecord.Builder setContext(android.content.Context a0) {
            return null;
        }

        public android.media.AudioRecord.Builder setAudioFormat(android.media.AudioFormat a0) {
            return null;
        }

        public android.media.AudioRecord.Builder setBufferSizeInBytes(int a0) {
            return null;
        }

        public android.media.AudioRecord.Builder setAudioPlaybackCaptureConfig(android.media.AudioPlaybackCaptureConfiguration a0) {
            return null;
        }

        public android.media.AudioRecord.Builder setPrivacySensitive(boolean a0) {
            return null;
        }

        public android.media.AudioRecord build() {
            return null;
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String CHANNELS = "android.media.audiorecord.channels";
        public static final java.lang.String ENCODING = "android.media.audiorecord.encoding";
        public static final java.lang.String LATENCY = "android.media.audiorecord.latency";
        public static final java.lang.String SAMPLERATE = "android.media.audiorecord.samplerate";
        public static final java.lang.String SOURCE = "android.media.audiorecord.source";

        public MetricsConstants() {
        }
    }

    public interface OnRecordPositionUpdateListener {

        default void onMarkerReached(android.media.AudioRecord a0) {
        }

        default void onPeriodicNotification(android.media.AudioRecord a0) {
        }
    }

    public interface OnRoutingChangedListener extends android.media.AudioRouting.OnRoutingChangedListener {

        default void onRoutingChanged(android.media.AudioRecord a0) {
        }

        default void onRoutingChanged(android.media.AudioRouting a0) {
        }
    }
}
