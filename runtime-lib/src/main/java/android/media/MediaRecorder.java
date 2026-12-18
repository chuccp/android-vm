package android.media;

/**
 * Guest 侧 android.media.MediaRecorder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaRecorder implements android.media.AudioRouting {

    public static final int MEDIA_ERROR_SERVER_DIED = 100;
    public static final int MEDIA_RECORDER_ERROR_UNKNOWN = 1;
    public static final int MEDIA_RECORDER_INFO_MAX_DURATION_REACHED = 800;
    public static final int MEDIA_RECORDER_INFO_MAX_FILESIZE_APPROACHING = 802;
    public static final int MEDIA_RECORDER_INFO_MAX_FILESIZE_REACHED = 801;
    public static final int MEDIA_RECORDER_INFO_NEXT_OUTPUT_FILE_STARTED = 803;
    public static final int MEDIA_RECORDER_INFO_UNKNOWN = 1;

    public MediaRecorder() {
    }

    public MediaRecorder(android.content.Context a0) {
    }

    public void setLogSessionId(android.media.metrics.LogSessionId a0) {
    }

    public android.media.metrics.LogSessionId getLogSessionId() {
        return null;
    }

    public void setCamera(android.hardware.Camera a0) {
    }

    public android.view.Surface getSurface() {
        return null;
    }

    public void setInputSurface(android.view.Surface a0) {
    }

    public void setPreviewDisplay(android.view.Surface a0) {
    }

    public void setAudioSource(int a0) {
    }

    public static int getAudioSourceMax() {
        return 0;
    }

    public void setPrivacySensitive(boolean a0) {
    }

    public boolean isPrivacySensitive() {
        return false;
    }

    public void setVideoSource(int a0) {
    }

    public void setProfile(android.media.CamcorderProfile a0) {
    }

    public void setAudioProfile(android.media.EncoderProfiles.AudioProfile a0) {
    }

    public void setVideoProfile(android.media.EncoderProfiles.VideoProfile a0) {
    }

    public void setCaptureRate(double a0) {
    }

    public void setOrientationHint(int a0) {
    }

    public void setLocation(float a0, float a1) {
    }

    public void setOutputFormat(int a0) {
    }

    public void setVideoSize(int a0, int a1) {
    }

    public void setVideoFrameRate(int a0) {
    }

    public void setMaxDuration(int a0) {
    }

    public void setMaxFileSize(long a0) {
    }

    public void setAudioEncoder(int a0) {
    }

    public void setVideoEncoder(int a0) {
    }

    public void setAudioSamplingRate(int a0) {
    }

    public void setAudioChannels(int a0) {
    }

    public void setAudioEncodingBitRate(int a0) {
    }

    public void setVideoEncodingBitRate(int a0) {
    }

    public void setVideoEncodingProfileLevel(int a0, int a1) {
    }

    public void setOutputFile(java.io.FileDescriptor a0) {
    }

    public void setOutputFile(java.io.File a0) {
    }

    public void setNextOutputFile(java.io.FileDescriptor a0) {
    }

    public void setOutputFile(java.lang.String a0) {
    }

    public void setNextOutputFile(java.io.File a0) {
    }

    public void prepare() {
    }

    public void start() {
    }

    public void stop() {
    }

    public void pause() {
    }

    public void resume() {
    }

    public void reset() {
    }

    public int getMaxAmplitude() {
        return 0;
    }

    public void setOnErrorListener(android.media.MediaRecorder.OnErrorListener a0) {
    }

    public void setOnInfoListener(android.media.MediaRecorder.OnInfoListener a0) {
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

    public java.util.List getActiveMicrophones() {
        return null;
    }

    public boolean setPreferredMicrophoneDirection(int a0) {
        return false;
    }

    public boolean setPreferredMicrophoneFieldDimension(float a0) {
        return false;
    }

    public void registerAudioRecordingCallback(java.util.concurrent.Executor a0, android.media.AudioManager.AudioRecordingCallback a1) {
    }

    public void unregisterAudioRecordingCallback(android.media.AudioManager.AudioRecordingCallback a0) {
    }

    public android.media.AudioRecordingConfiguration getActiveRecordingConfiguration() {
        return null;
    }

    public void release() {
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public void finalize() {
    }

    public final class AudioEncoder {

        public static final int AAC = 3;
        public static final int AAC_ELD = 5;
        public static final int AMR_NB = 1;
        public static final int AMR_WB = 2;
        public static final int DEFAULT = 0;
        public static final int HE_AAC = 4;
        public static final int OPUS = 7;
        public static final int VORBIS = 6;

        public AudioEncoder() {
        }

        public AudioEncoder(android.media.MediaRecorder a0) {
        }
    }

    public final class AudioSource {

        public static final int CAMCORDER = 5;
        public static final int DEFAULT = 0;
        public static final int MIC = 1;
        public static final int REMOTE_SUBMIX = 8;
        public static final int UNPROCESSED = 9;
        public static final int VOICE_CALL = 4;
        public static final int VOICE_COMMUNICATION = 7;
        public static final int VOICE_DOWNLINK = 3;
        public static final int VOICE_PERFORMANCE = 10;
        public static final int VOICE_RECOGNITION = 6;
        public static final int VOICE_UPLINK = 2;

        public AudioSource() {
        }

        public AudioSource(android.media.MediaRecorder a0) {
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String AUDIO_BITRATE = "android.media.mediarecorder.audio-bitrate";
        public static final java.lang.String AUDIO_CHANNELS = "android.media.mediarecorder.audio-channels";
        public static final java.lang.String AUDIO_SAMPLERATE = "android.media.mediarecorder.audio-samplerate";
        public static final java.lang.String AUDIO_TIMESCALE = "android.media.mediarecorder.audio-timescale";
        public static final java.lang.String CAPTURE_FPS = "android.media.mediarecorder.capture-fps";
        public static final java.lang.String CAPTURE_FPS_ENABLE = "android.media.mediarecorder.capture-fpsenable";
        public static final java.lang.String FRAMERATE = "android.media.mediarecorder.frame-rate";
        public static final java.lang.String HEIGHT = "android.media.mediarecorder.height";
        public static final java.lang.String MOVIE_TIMESCALE = "android.media.mediarecorder.movie-timescale";
        public static final java.lang.String ROTATION = "android.media.mediarecorder.rotation";
        public static final java.lang.String VIDEO_BITRATE = "android.media.mediarecorder.video-bitrate";
        public static final java.lang.String VIDEO_IFRAME_INTERVAL = "android.media.mediarecorder.video-iframe-interval";
        public static final java.lang.String VIDEO_LEVEL = "android.media.mediarecorder.video-encoder-level";
        public static final java.lang.String VIDEO_PROFILE = "android.media.mediarecorder.video-encoder-profile";
        public static final java.lang.String VIDEO_TIMESCALE = "android.media.mediarecorder.video-timescale";
        public static final java.lang.String WIDTH = "android.media.mediarecorder.width";

        public MetricsConstants() {
        }
    }

    public interface OnErrorListener {

        default void onError(android.media.MediaRecorder a0, int a1, int a2) {
        }
    }

    public interface OnInfoListener {

        default void onInfo(android.media.MediaRecorder a0, int a1, int a2) {
        }
    }

    public final class OutputFormat {

        public static final int AAC_ADTS = 6;
        public static final int AMR_NB = 3;
        public static final int AMR_WB = 4;
        public static final int DEFAULT = 0;
        public static final int MPEG_2_TS = 8;
        public static final int MPEG_4 = 2;
        public static final int OGG = 11;
        public static final int RAW_AMR = 3;
        public static final int THREE_GPP = 1;
        public static final int WEBM = 9;

        public OutputFormat() {
        }

        public OutputFormat(android.media.MediaRecorder a0) {
        }
    }

    public final class VideoEncoder {

        public static final int AV1 = 8;
        public static final int DEFAULT = 0;
        public static final int DOLBY_VISION = 7;
        public static final int H263 = 1;
        public static final int H264 = 2;
        public static final int HEVC = 5;
        public static final int MPEG_4_SP = 3;
        public static final int VP8 = 4;
        public static final int VP9 = 6;

        public VideoEncoder() {
        }

        public VideoEncoder(android.media.MediaRecorder a0) {
        }
    }

    public final class VideoSource {

        public static final int CAMERA = 1;
        public static final int DEFAULT = 0;
        public static final int SURFACE = 2;

        public VideoSource() {
        }

        public VideoSource(android.media.MediaRecorder a0) {
        }
    }
}
