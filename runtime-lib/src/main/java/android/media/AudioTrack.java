package android.media;

/** Guest 侧 android.media.AudioTrack（真实状态机 + 实时消费节拍）。 */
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

    private int sampleRate = 44100;
    private int channelCount = 2;
    private int encoding = AudioFormat.ENCODING_PCM_16BIT;
    private int bufferSizeInBytes;
    private int state = STATE_UNINITIALIZED;
    private int playState = PLAYSTATE_STOPPED;
    private int sessionId;
    private int mode = MODE_STREAM;
    private int hostHandle = 0;
    private long mNativeTrackInJavaObj;
    private float volume = 1.0f;
    private float leftVolume = 1.0f;
    private float rightVolume = 1.0f;
    private long writtenFrames;
    private long consumedAtPlayStart;
    private long playStartNanos;
    private boolean playingClock;

    public AudioTrack() {
        this(AudioFormat.ENCODING_PCM_16BIT, 44100, AudioFormat.CHANNEL_OUT_STEREO, 4096, MODE_STREAM, 0);
    }

    public AudioTrack(int streamType, int sampleRateInHz, int channelConfig, int audioFormat,
            int bufferSizeInBytes, int mode) {
        this(audioFormat, sampleRateInHz, channelConfig, bufferSizeInBytes, mode, 0, true);
    }

    public AudioTrack(int streamType, int sampleRateInHz, int channelConfig, int audioFormat,
            int bufferSizeInBytes, int mode, int sessionId) {
        this(audioFormat, sampleRateInHz, channelConfig, bufferSizeInBytes, mode, sessionId, true);
    }

    private AudioTrack(int audioFormat, int sampleRateInHz, int channelConfig, int bufferSizeInBytes, int mode, int sessionId, boolean internal) {
        this.encoding = audioFormat;
        this.sampleRate = sampleRateInHz > 0 ? sampleRateInHz : 44100;
        this.channelCount = channelCountFromMask(channelConfig);
        this.bufferSizeInBytes = bufferSizeInBytes > 0 ? bufferSizeInBytes : 8192;
        this.sessionId = sessionId;
        this.mode = mode;
        this.state = STATE_INITIALIZED;
        openHost();
        mNativeTrackInJavaObj = hostHandle;
    }

    public AudioTrack(android.media.AudioAttributes attributes, android.media.AudioFormat format,
            int bufferSizeInBytes, int mode, int sessionId) {
        this(format != null ? format.getEncoding() : AudioFormat.ENCODING_PCM_16BIT,
                format != null ? format.getSampleRate() : 44100,
                format != null ? format.getChannelMask() : AudioFormat.CHANNEL_OUT_STEREO,
                bufferSizeInBytes, mode, sessionId, true);
        if (format != null && format.getChannelCount() > 0) {
            this.channelCount = format.getChannelCount();
        }
    }

    private static int channelCountFromMask(int mask) {
        if (mask == 0) return 2;
        int count = 0;
        int m = mask;
        while (m != 0) {
            count += (m & 1);
            m >>>= 1;
        }
        return count > 0 ? count : 2;
    }

    private int bytesPerSample() {
        if (encoding == AudioFormat.ENCODING_PCM_8BIT) return 1;
        if (encoding == AudioFormat.ENCODING_PCM_24BIT_PACKED) return 3;
        if (encoding == AudioFormat.ENCODING_PCM_FLOAT || encoding == AudioFormat.ENCODING_PCM_32BIT) return 4;
        return 2;
    }

    private void openHost() {
        try {
            int h = android.hardware.VmHostAudio.open(sampleRate, channelCount, encoding,
                    bufferSizeInBytes);
            if (h > 0) hostHandle = h;
        } catch (Throwable ignored) {
            hostHandle = 0;
        }
    }

    private void closeHost() {
        int h = hostHandle;
        hostHandle = 0;
        mNativeTrackInJavaObj = 0;
        if (h != 0) {
            try { android.hardware.VmHostAudio.release(h); } catch (Throwable ignored) {}
        }
    }

    private int frameSize() {
        return bytesPerSample() * channelCount;
    }

    private long consumedFramesNow() {
        long base = consumedAtPlayStart;
        if (playingClock) {
            long elapsed = System.nanoTime() - playStartNanos;
            if (elapsed > 0) {
                base += (elapsed / 1000000000L) * sampleRate + ((elapsed % 1000000000L) * sampleRate) / 1000000000L;
            }
        }
        if (base > writtenFrames) base = writtenFrames;
        return base;
    }

    private void syncClock() {
        long now = consumedFramesNow();
        consumedAtPlayStart = now;
        playStartNanos = System.nanoTime();
    }

    public void setOffloadDelayPadding(int delayInFrames, int paddingInFrames) {}
    public int getOffloadDelay() { return 0; }
    public int getOffloadPadding() { return 0; }
    public void setOffloadEndOfStream() {}
    public boolean isOffloadedPlayback() { return false; }
    public static boolean isDirectPlaybackSupported(android.media.AudioFormat format, android.media.AudioAttributes attrs) { return false; }
    public boolean setAudioDescriptionMixLeveldB(float level) { return false; }
    public float getAudioDescriptionMixLeveldB() { return 0.0f; }
    public boolean setDualMonoMode(int mode) { return false; }
    public int getDualMonoMode() { return 0; }
    public void release() {
        state = STATE_UNINITIALIZED;
        playState = PLAYSTATE_STOPPED;
        playingClock = false;
        closeHost();
    }
    public void finalize() { release(); }
    public static float getMinVolume() { return 0.0f; }
    public static float getMaxVolume() { return 1.0f; }
    public int getSampleRate() { return sampleRate; }
    public int getPlaybackRate() { return 100; }
    public android.media.PlaybackParams getPlaybackParams() { return new android.media.PlaybackParams(); }
    public android.media.AudioAttributes getAudioAttributes() { return new android.media.AudioAttributes(); }
    public int getAudioFormat() { return encoding; }
    public int getStreamType() { return 3; }
    public int getChannelConfiguration() { return AudioFormat.CHANNEL_OUT_STEREO; }
    public android.media.AudioFormat getFormat() {
        return new AudioFormat.Builder().setEncoding(encoding).setSampleRate(sampleRate)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build();
    }
    public int getChannelCount() { return channelCount; }
    public int getState() { return state; }
    public int getPlayState() { return playState; }
    public int getBufferSizeInFrames() { return bufferSizeInBytes / frameSize(); }
    public int setBufferSizeInFrames(int bufferSizeInFrames) { return getBufferSizeInFrames(); }
    public int getBufferCapacityInFrames() { return getBufferSizeInFrames(); }
    public int setStartThresholdInFrames(int startThresholdInFrames) { return 0; }
    public int getStartThresholdInFrames() { return 0; }
    public int getNativeFrameCount() { return getBufferSizeInFrames(); }
    public int getNotificationMarkerPosition() { return 0; }
    public int getPositionNotificationPeriod() { return 0; }
    public int getPlaybackHeadPosition() { return (int) (consumedFramesNow() & 0x7fffffffL); }
    public int getUnderrunCount() { return 0; }
    public int getPerformanceMode() { return PERFORMANCE_MODE_NONE; }
    public int getLatency() { return 0; }
    public static int getNativeOutputSampleRate(int streamType) { return 48000; }
    public static int getMinBufferSize(int sampleRateInHz, int channelConfig, int audioFormat) {
        int sr = sampleRateInHz > 0 ? sampleRateInHz : 44100;
        int ch = channelCountFromMask(channelConfig);
        int bps = audioFormat == AudioFormat.ENCODING_PCM_8BIT ? 1
                : (audioFormat == AudioFormat.ENCODING_PCM_FLOAT || audioFormat == AudioFormat.ENCODING_PCM_32BIT) ? 4 : 2;
        int frames = sr / 4;
        if (frames < 1024) frames = 1024;
        return frames * ch * bps;
    }
    public int getAudioSessionId() { return sessionId; }
    public boolean getTimestamp(android.media.AudioTimestamp timestamp) {
        if (timestamp == null) return false;
        timestamp.framePosition = consumedFramesNow();
        timestamp.nanoTime = System.nanoTime();
        return true;
    }
    public android.os.PersistableBundle getMetrics() { return null; }
    public void setPlaybackPositionUpdateListener(android.media.AudioTrack.OnPlaybackPositionUpdateListener listener) {}
    public void setPlaybackPositionUpdateListener(android.media.AudioTrack.OnPlaybackPositionUpdateListener listener, android.os.Handler handler) {}
    public int setStereoVolume(float leftGain, float rightGain) {
        leftVolume = leftGain;
        rightVolume = rightGain;
        volume = 0.5f * (leftGain + rightGain);
        syncHostVolume();
        return 0;
    }
    public int setVolume(float gain) {
        volume = gain;
        leftVolume = gain;
        rightVolume = gain;
        syncHostVolume();
        return 0;
    }

    private void syncHostVolume() {
        int h = hostHandle;
        if (h != 0) {
            try { android.hardware.VmHostAudio.setVolume(h, volume); } catch (Throwable ignored) {}
        }
    }
    public android.media.VolumeShaper createVolumeShaper(android.media.VolumeShaper.Configuration configuration) { return null; }
    public int setPlaybackRate(int sampleRateInHz) { return 0; }
    public void setPlaybackParams(android.media.PlaybackParams params) {}
    public int setNotificationMarkerPosition(int markerInFrames) { return 0; }
    public int setPositionNotificationPeriod(int periodInFrames) { return 0; }
    public int setPlaybackHeadPosition(int positionInFrames) { return 0; }
    public int setLoopPoints(int startInFrames, int endInFrames, int loopCount) { return 0; }
    public int setPresentation(android.media.AudioPresentation presentation) { return 0; }
    public void setState(int state) { this.state = state; }

    public void play() {
        android.util.Log.i("NestVmAudioJ", "AudioTrack.play state=" + state + " playState=" + playState + " host=" + hostHandle);
        if (state != STATE_INITIALIZED) return;
        if (playState != PLAYSTATE_PLAYING) {
            syncClock();
            playState = PLAYSTATE_PLAYING;
            playingClock = true;
            playStartNanos = System.nanoTime();
            int h = hostHandle;
            if (h != 0) {
                try { android.hardware.VmHostAudio.play(h); } catch (Throwable ignored) {}
            }
        }
    }

    public void stop() {
        syncClock();
        playingClock = false;
        playState = PLAYSTATE_STOPPED;
        int h = hostHandle;
        if (h != 0) {
            try { android.hardware.VmHostAudio.stop(h); } catch (Throwable ignored) {}
        }
    }

    public void pause() {
        syncClock();
        playingClock = false;
        playState = PLAYSTATE_PAUSED;
        int h = hostHandle;
        if (h != 0) {
            try { android.hardware.VmHostAudio.pause(h); } catch (Throwable ignored) {}
        }
    }

    public void flush() {
        playingClock = false;
        writtenFrames = 0;
        consumedAtPlayStart = 0;
        playStartNanos = 0;
        int h = hostHandle;
        if (h != 0) {
            try { android.hardware.VmHostAudio.flush(h); } catch (Throwable ignored) {}
        }
    }

    public int write(byte[] audioData, int offsetInBytes, int sizeInBytes) {
        return write(audioData, offsetInBytes, sizeInBytes, WRITE_BLOCKING);
    }
    public int write(byte[] audioData, int offsetInBytes, int sizeInBytes, int writeMode) {
        if (audioData == null) throw new NullPointerException("audioData");
        if (offsetInBytes < 0 || sizeInBytes < 0 || offsetInBytes > audioData.length - sizeInBytes) {
            throw new IllegalArgumentException("bad offset/size");
        }
        return writeBytes(audioData, offsetInBytes, sizeInBytes, writeMode);
    }
    public int write(short[] audioData, int offsetInShorts, int sizeInShorts) {
        return write(audioData, offsetInShorts, sizeInShorts, WRITE_BLOCKING);
    }
    public int write(short[] audioData, int offsetInShorts, int sizeInShorts, int writeMode) {
        if (audioData == null) throw new NullPointerException("audioData");
        if (offsetInShorts < 0 || sizeInShorts < 0 ||
                offsetInShorts > audioData.length - sizeInShorts) {
            throw new IllegalArgumentException("bad offset/size");
        }
        if (state != STATE_INITIALIZED || sizeInShorts <= 0) return 0;
        byte[] bytes = new byte[sizeInShorts * 2];
        for (int i = 0; i < sizeInShorts; i++) {
            short v = audioData[offsetInShorts + i];
            bytes[i * 2] = (byte) (v & 0xff);
            bytes[i * 2 + 1] = (byte) ((v >>> 8) & 0xff);
        }
        return writeBytes(bytes, 0, bytes.length, writeMode);
    }
    public int write(float[] audioData, int offsetInFloats, int sizeInFloats) {
        return write(audioData, offsetInFloats, sizeInFloats, WRITE_BLOCKING);
    }
    public int write(float[] audioData, int offsetInFloats, int sizeInFloats, int writeMode) {
        if (audioData == null) throw new NullPointerException("audioData");
        if (offsetInFloats < 0 || sizeInFloats < 0 ||
                offsetInFloats > audioData.length - sizeInFloats) {
            throw new IllegalArgumentException("bad offset/size");
        }
        if (state != STATE_INITIALIZED || sizeInFloats <= 0) return 0;
        byte[] bytes = new byte[sizeInFloats * 4];
        for (int i = 0; i < sizeInFloats; i++) {
            int bits = Float.floatToIntBits(audioData[offsetInFloats + i]);
            bytes[i * 4] = (byte) (bits & 0xff);
            bytes[i * 4 + 1] = (byte) ((bits >>> 8) & 0xff);
            bytes[i * 4 + 2] = (byte) ((bits >>> 16) & 0xff);
            bytes[i * 4 + 3] = (byte) ((bits >>> 24) & 0xff);
        }
        return writeBytes(bytes, 0, bytes.length, writeMode);
    }
    public int write(java.nio.ByteBuffer audioData, int sizeInBytes, int writeMode) {
        return write(audioData, sizeInBytes, writeMode, 0);
    }
    public int write(java.nio.ByteBuffer audioData, int sizeInBytes, int writeMode, long presentationTimeUs) {
        if (audioData == null) throw new NullPointerException("audioData");
        if (sizeInBytes < 0) throw new IllegalArgumentException("negative size");
        if (state != STATE_INITIALIZED || sizeInBytes == 0) return 0;
        int available = audioData.remaining();
        int toWrite = sizeInBytes < available ? sizeInBytes : available;
        if (toWrite <= 0) return 0;
        byte[] bytes = new byte[toWrite];
        int startPos = audioData.position();
        java.nio.ByteBuffer dup = audioData.duplicate();
        dup.get(bytes, 0, toWrite);
        int written = writeBytes(bytes, 0, toWrite, writeMode);
        audioData.position(startPos + written);
        return written;
    }

    private int writeBytes(byte[] data, int offset, int sizeInBytes, int writeMode) {
        if (state != STATE_INITIALIZED || sizeInBytes <= 0) return 0;
        int fs = frameSize();
        if (fs <= 0) return 0;
        int frames = sizeInBytes / fs;
        if (frames <= 0) return 0;
        int capacityFrames = getBufferSizeInFrames();
        if (capacityFrames < 256) capacityFrames = 256;
        int remaining = frames;
        int offsetBytes = offset;
        while (remaining > 0) {
            long consumed = consumedFramesNow();
            long free = capacityFrames - (writtenFrames - consumed);
            if (free <= 0) {
                if (writeMode == WRITE_NON_BLOCKING) break;
                try { Thread.sleep(2); } catch (InterruptedException e) {}
                continue;
            }
            int chunk = free < remaining ? (int) free : remaining;
            int chunkBytes = chunk * fs;
            int acceptedFrames = chunk;
            int h = hostHandle;
            if (h != 0) {
                int n = -1;
                try {
                    n = android.hardware.VmHostAudio.write(h, data, offsetBytes, chunkBytes,
                            writeMode);
                } catch (Throwable ignored) {
                    n = -1;
                }
                if (n < 0) {
                    // 宿主输出流失效：关闭桥接，保留 guest 计时回退（不中断解码链）。
                    closeHost();
                } else {
                    acceptedFrames = n / fs;
                    if (acceptedFrames <= 0) {
                        if (writeMode == WRITE_NON_BLOCKING) break;
                        try { Thread.sleep(1); } catch (InterruptedException e) {}
                        continue;
                    }
                }
            }
            writtenFrames += acceptedFrames;
            remaining -= acceptedFrames;
            offsetBytes += acceptedFrames * fs;
            if (writeMode == WRITE_NON_BLOCKING && acceptedFrames < chunk) break;
        }
        return (frames - remaining) * fs;
    }

    public int reloadStaticData() { return 0; }
    public int attachAuxEffect(int effectId) { return 0; }
    public int setAuxEffectSendLevel(float level) { return 0; }
    public boolean setPreferredDevice(android.media.AudioDeviceInfo deviceInfo) { return false; }
    public android.media.AudioDeviceInfo getPreferredDevice() { return null; }
    public android.media.AudioDeviceInfo getRoutedDevice() { return null; }
    public void addOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener listener, android.os.Handler handler) {}
    public void removeOnRoutingChangedListener(android.media.AudioRouting.OnRoutingChangedListener listener) {}
    public void addOnCodecFormatChangedListener(java.util.concurrent.Executor executor, android.media.AudioTrack.OnCodecFormatChangedListener listener) {}
    public void removeOnCodecFormatChangedListener(android.media.AudioTrack.OnCodecFormatChangedListener listener) {}
    public void registerStreamEventCallback(java.util.concurrent.Executor executor, android.media.AudioTrack.StreamEventCallback callback) {}
    public void unregisterStreamEventCallback(android.media.AudioTrack.StreamEventCallback callback) {}
    public void setLogSessionId(android.media.metrics.LogSessionId logSessionId) {}
    public android.media.metrics.LogSessionId getLogSessionId() { return android.media.metrics.LogSessionId.LOG_SESSION_ID_NONE; }

    public static class Builder {
        private android.media.AudioAttributes attributes = new android.media.AudioAttributes();
        private android.media.AudioFormat format = new android.media.AudioFormat();
        private int bufferSizeInBytes;
        private int transferMode = MODE_STREAM;
        private int sessionId = 0;

        public Builder() {}
        public android.media.AudioTrack.Builder setContext(android.content.Context context) { return this; }
        public android.media.AudioTrack.Builder setAudioAttributes(android.media.AudioAttributes attributes) { this.attributes = attributes; return this; }
        public android.media.AudioTrack.Builder setAudioFormat(android.media.AudioFormat format) { this.format = format; return this; }
        public android.media.AudioTrack.Builder setBufferSizeInBytes(int bufferSizeInBytes) { this.bufferSizeInBytes = bufferSizeInBytes; return this; }
        public android.media.AudioTrack.Builder setEncapsulationMode(int encapsulationMode) { return this; }
        public android.media.AudioTrack.Builder setTransferMode(int mode) { this.transferMode = mode; return this; }
        public android.media.AudioTrack.Builder setSessionId(int sessionId) { this.sessionId = sessionId; return this; }
        public android.media.AudioTrack.Builder setPerformanceMode(int performanceMode) { return this; }
        public android.media.AudioTrack.Builder setOffloadedPlayback(boolean offloadedPlayback) { return this; }
        public android.media.AudioTrack build() {
            return new AudioTrack(attributes, format, bufferSizeInBytes, transferMode, sessionId);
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
