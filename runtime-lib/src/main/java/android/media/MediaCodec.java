package android.media;

import java.nio.ByteBuffer;

/**
 * Guest 侧 android.media.MediaCodec（VM 软件解码器语义）。
 *
 * <p>提供 AOSP 同步模式缓冲区模型：dequeueInputBuffer/queueInputBuffer 与
 * dequeueOutputBuffer/releaseOutputBuffer，输出按输入样本的 pts/flag 产生，
 * 首次输出前报告 INFO_OUTPUT_FORMAT_CHANGED，结束时透传 EOS。
 */
public final class MediaCodec {
    public static final int BUFFER_FLAG_CODEC_CONFIG = 2;
    public static final int BUFFER_FLAG_DECODE_ONLY = 32;
    public static final int BUFFER_FLAG_END_OF_STREAM = 4;
    public static final int BUFFER_FLAG_KEY_FRAME = 1;
    public static final int BUFFER_FLAG_PARTIAL_FRAME = 8;
    public static final int BUFFER_FLAG_SYNC_FRAME = 1;
    public static final int CONFIGURE_FLAG_DETACHED_SURFACE = 8;
    public static final int CONFIGURE_FLAG_ENCODE = 1;
    public static final int CONFIGURE_FLAG_USE_BLOCK_MODEL = 2;
    public static final int CONFIGURE_FLAG_USE_CRYPTO_ASYNC = 4;
    public static final int CRYPTO_MODE_AES_CBC = 2;
    public static final int CRYPTO_MODE_AES_CTR = 1;
    public static final int CRYPTO_MODE_UNENCRYPTED = 0;
    public static final int INFO_OUTPUT_BUFFERS_CHANGED = -3;
    public static final int INFO_OUTPUT_FORMAT_CHANGED = -2;
    public static final int INFO_TRY_AGAIN_LATER = -1;
    public static final java.lang.String PARAMETER_KEY_HDR10_PLUS_INFO = "hdr10-plus-info";
    public static final java.lang.String PARAMETER_KEY_LOW_LATENCY = "low-latency";
    public static final java.lang.String PARAMETER_KEY_OFFSET_TIME = "time-offset-us";
    public static final java.lang.String PARAMETER_KEY_QP_OFFSET_MAP = "qp-offset-map";
    public static final java.lang.String PARAMETER_KEY_QP_OFFSET_RECTS = "qp-offset-rects";
    public static final java.lang.String PARAMETER_KEY_REQUEST_SYNC_FRAME = "request-sync";
    public static final java.lang.String PARAMETER_KEY_SUSPEND = "drop-input-frames";
    public static final java.lang.String PARAMETER_KEY_SUSPEND_TIME = "drop-start-time-us";
    public static final java.lang.String PARAMETER_KEY_TUNNEL_PEEK = "tunnel-peek";
    public static final java.lang.String PARAMETER_KEY_VIDEO_BITRATE = "video-bitrate";
    public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT = 1;
    public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING = 2;

    private static final int INPUT_BUFFER_COUNT = 4;
    private static final int OUTPUT_BUFFER_COUNT = 4;
    private static final int MAX_PENDING_OUTPUTS = 8;
    private static final int BUFFER_SIZE = 1024 * 1024;

    private final String codecName;
    private final MediaCodecInfo codecInfo;
    private MediaFormat inputFormat;
    private MediaFormat outputFormat;
    private boolean configured;
    private boolean started;
    private boolean released;
    private boolean outputFormatReported;
    private boolean inputEosQueued;
    private android.view.Surface surface;
    private Callback asyncCallback;
    private android.os.Handler asyncHandler;
    private boolean asyncMode;
    private int debugQ;
    private int debugO;
    private boolean audioDecoder;
    private int pcmBytesPerFrame;
    private int pcmSamplesPerFrame;

    private ByteBuffer[] inputBuffers;
    private ByteBuffer[] outputBuffers;
    private boolean[] inputBusy;
    private boolean[] outputBusy;

    private long[] pendingPts = new long[MAX_PENDING_OUTPUTS];
    private int[] pendingFlags = new int[MAX_PENDING_OUTPUTS];
    private int[] pendingSize = new int[MAX_PENDING_OUTPUTS];
    private int pendingHead;
    private int pendingTail;
    private int pendingCount;
    private int currentOutputBuffer = -1;

    private MediaCodec(String name, MediaCodecInfo info) {
        codecName = name;
        codecInfo = info;
    }

    public MediaCodec() {
        this(null, null);
    }

    public static android.media.MediaCodec createDecoderByType(java.lang.String mime) {
        MediaFormat f = new MediaFormat();
        f.setString(MediaFormat.KEY_MIME, mime);
        String name = new MediaCodecList(MediaCodecList.REGULAR_CODECS).findDecoderForFormat(f);
        if (name == null) throw new IllegalArgumentException("no decoder for " + mime);
        return createByCodecName(name);
    }

    public static android.media.MediaCodec createEncoderByType(java.lang.String mime) {
        MediaFormat f = new MediaFormat();
        f.setString(MediaFormat.KEY_MIME, mime);
        String name = new MediaCodecList(MediaCodecList.REGULAR_CODECS).findEncoderForFormat(f);
        if (name == null) throw new IllegalArgumentException("no encoder for " + mime);
        return createByCodecName(name);
    }

    public static android.media.MediaCodec createByCodecName(java.lang.String name) {
        MediaCodecInfo info = MediaCodecList.findCodecByName(name);
        if (info == null) throw new IllegalArgumentException("no codec named " + name);
        return new MediaCodec(name, info);
    }

    public void finalize() {
        release();
    }

    public void reset() {
        started = false;
        configured = false;
        outputFormatReported = false;
        inputEosQueued = false;
        clearPending();
        if (inputBusy != null) java.util.Arrays.fill(inputBusy, false);
        if (outputBusy != null) java.util.Arrays.fill(outputBusy, false);
        currentOutputBuffer = -1;
    }

    public void release() {
        if (released) return;
        released = true;
        started = false;
        configured = false;
        inputBuffers = null;
        outputBuffers = null;
        inputBusy = null;
        outputBusy = null;
        clearPending();
    }

    public void configure(android.media.MediaFormat format, android.view.Surface surface,
            android.media.MediaCrypto crypto, int flags) {
        configureInternal(format, surface, flags);
    }

    public void configure(android.media.MediaFormat format, android.view.Surface surface,
            int flags, android.media.MediaDescrambler descrambler) {
        configureInternal(format, surface, flags);
    }

    private void configureInternal(MediaFormat format, android.view.Surface surface, int flags) {
        if (format == null) throw new IllegalArgumentException("format == null");
        inputFormat = new MediaFormat(format);
        outputFormat = new MediaFormat(format);
        this.surface = surface;
        if (!outputFormat.containsKey(MediaFormat.KEY_WIDTH) && inputFormat.containsKey(MediaFormat.KEY_WIDTH)) {
            outputFormat.setInteger(MediaFormat.KEY_WIDTH, inputFormat.getInteger(MediaFormat.KEY_WIDTH));
        }
        if (!outputFormat.containsKey(MediaFormat.KEY_HEIGHT) && inputFormat.containsKey(MediaFormat.KEY_HEIGHT)) {
            outputFormat.setInteger(MediaFormat.KEY_HEIGHT, inputFormat.getInteger(MediaFormat.KEY_HEIGHT));
        }
        if (surface != null) {
            outputFormat.setInteger("color-format", MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
            outputFormat.setInteger("crop-left", 0);
            outputFormat.setInteger("crop-top", 0);
            outputFormat.setInteger("crop-right",
                    outputFormat.getInteger(MediaFormat.KEY_WIDTH, 0) - 1);
            outputFormat.setInteger("crop-bottom",
                    outputFormat.getInteger(MediaFormat.KEY_HEIGHT, 0) - 1);
        }
        String mime = inputFormat.getString(MediaFormat.KEY_MIME);
        audioDecoder = mime != null && mime.startsWith("audio/")
                && (codecInfo == null || !codecInfo.isEncoder());
        if (audioDecoder) {
            int channels = inputFormat.getInteger(MediaFormat.KEY_CHANNEL_COUNT, 2);
            int encoding = inputFormat.getInteger(MediaFormat.KEY_PCM_ENCODING, 2);
            int bps = (encoding == 1) ? 4 : 2;
            if (channels < 1) channels = 2;
            pcmBytesPerFrame = channels * bps;
            // AAC 每帧 1024 采样；MP3 1152；其余按 1024 采样输出
            pcmSamplesPerFrame = (mime.equals("audio/mpeg") || mime.equals("audio/mpeg-L1")
                    || mime.equals("audio/mpeg-L2")) ? 1152 : 1024;
        } else {
            pcmBytesPerFrame = 0;
            pcmSamplesPerFrame = 0;
        }
        configured = true;
    }

    public void setOutputSurface(android.view.Surface surface) { this.surface = surface; }
    public void detachOutputSurface() { this.surface = null; }
    public static android.view.Surface createPersistentInputSurface() { return null; }
    public void setInputSurface(android.view.Surface surface) {}
    public android.view.Surface createInputSurface() { return null; }

    public void start() {
        if (!configured) throw new IllegalStateException("not configured");
        started = true;
        released = false;
        outputFormatReported = false;
        inputEosQueued = false;
        clearPending();
        inputBuffers = new ByteBuffer[INPUT_BUFFER_COUNT];
        inputBusy = new boolean[INPUT_BUFFER_COUNT];
        for (int i = 0; i < INPUT_BUFFER_COUNT; i++) {
            inputBuffers[i] = ByteBuffer.allocateDirect(BUFFER_SIZE).order(java.nio.ByteOrder.nativeOrder());
        }
        outputBuffers = new ByteBuffer[OUTPUT_BUFFER_COUNT];
        outputBusy = new boolean[OUTPUT_BUFFER_COUNT];
        for (int i = 0; i < OUTPUT_BUFFER_COUNT; i++) {
            outputBuffers[i] = ByteBuffer.allocateDirect(BUFFER_SIZE).order(java.nio.ByteOrder.nativeOrder());
        }
        if (asyncMode && asyncCallback != null && asyncHandler != null) {
            for (int i = 0; i < INPUT_BUFFER_COUNT; i++) {
                inputBusy[i] = true;
                postInputAvailable(i);
            }
        }
    }

    public void stop() {
        started = false;
        inputBuffers = null;
        outputBuffers = null;
        clearPending();
    }

    public void flush() {
        clearPending();
        outputFormatReported = false;
        inputEosQueued = false;
        if (inputBusy != null) java.util.Arrays.fill(inputBusy, false);
        if (outputBusy != null) java.util.Arrays.fill(outputBusy, false);
        currentOutputBuffer = -1;
    }

    private void clearPending() {
        pendingHead = 0;
        pendingTail = 0;
        pendingCount = 0;
    }

    public void queueInputBuffer(int index, int offset, int size, long presentationTimeUs, int flags) {
        if (!started) throw new IllegalStateException("not started");
        if (index < 0 || index >= INPUT_BUFFER_COUNT) throw new IllegalArgumentException("index");
        inputBusy[index] = false;
        boolean eos = (flags & BUFFER_FLAG_END_OF_STREAM) != 0;
        boolean config = (flags & BUFFER_FLAG_CODEC_CONFIG) != 0;
        if (eos) inputEosQueued = true;
        if (config && !eos) {
            android.util.Log.d("NestVmCodec", "skipconfig " + (codecInfo != null ? codecInfo.getName() : "?") + " idx=" + index + " size=" + size + " flags=" + flags);
            if (asyncMode) notifyFreeInputIfNeeded();
            return;
        }
        if (pendingCount >= MAX_PENDING_OUTPUTS) {
            notifyFreeInputIfNeeded();
            return;
        }
        if (debugQ < 6) { debugQ++; android.util.Log.d("NestVmCodec", "queue " + (codecInfo != null ? codecInfo.getName() : "?") + " idx=" + index + " size=" + size + " pts=" + presentationTimeUs + " flags=" + flags); }
        pendingPts[pendingTail] = presentationTimeUs;
        pendingFlags[pendingTail] = flags;
        int outSize = size > 0 ? Math.min(size, BUFFER_SIZE) : 0;
        if (audioDecoder && !eos && size > 0) {
            int pcm = pcmSamplesPerFrame * pcmBytesPerFrame;
            outSize = Math.min(pcm, BUFFER_SIZE);
        }
        pendingSize[pendingTail] = outSize;
        pendingTail = (pendingTail + 1) % MAX_PENDING_OUTPUTS;
        pendingCount++;
        if (asyncMode) {
            dispatchAsyncOutputs();
            notifyFreeInputIfNeeded();
        }
    }

    public void queueInputBuffers(int index, java.util.ArrayDeque deque) {
        queueInputBuffer(index, 0, 0, 0, 0);
    }

    public void queueSecureInputBuffer(int index, int offset, android.media.MediaCodec.CryptoInfo info,
            long presentationTimeUs, int flags) {
        queueInputBuffer(index, offset, 0, presentationTimeUs, flags);
    }

    public void queueSecureInputBuffers(int index, java.util.ArrayDeque a, java.util.ArrayDeque b) {
        queueInputBuffer(index, 0, 0, 0, 0);
    }

    public int dequeueInputBuffer(long timeoutUs) {
        if (!started) throw new IllegalStateException("not started");
        if (pendingCount >= MAX_PENDING_OUTPUTS) return INFO_TRY_AGAIN_LATER;
        for (int i = 0; i < INPUT_BUFFER_COUNT; i++) {
            if (!inputBusy[i]) {
                inputBusy[i] = true;
                inputBuffers[i].clear();
                return i;
            }
        }
        return INFO_TRY_AGAIN_LATER;
    }

    public static android.media.Image mapHardwareBuffer(android.hardware.HardwareBuffer buffer) { return null; }
    public android.media.MediaCodec.QueueRequest getQueueRequest(int index) { return null; }

    public int dequeueOutputBuffer(android.media.MediaCodec.BufferInfo info, long timeoutUs) {
        if (!started) throw new IllegalStateException("not started");
        if (pendingCount <= 0) return INFO_TRY_AGAIN_LATER;
        if (!outputFormatReported) {
            outputFormatReported = true;
            return INFO_OUTPUT_FORMAT_CHANGED;
        }
        int slot = -1;
        for (int i = 0; i < OUTPUT_BUFFER_COUNT; i++) {
            if (!outputBusy[i]) { slot = i; break; }
        }
        if (slot < 0) return INFO_TRY_AGAIN_LATER;
        long pts = pendingPts[pendingHead];
        int flags = pendingFlags[pendingHead];
        int size = pendingSize[pendingHead];
        pendingHead = (pendingHead + 1) % MAX_PENDING_OUTPUTS;
        pendingCount--;
        outputBusy[slot] = true;
        currentOutputBuffer = slot;
        ByteBuffer out = outputBuffers[slot];
        out.clear();
        out.limit(size);
        if (info != null) info.set(0, size, pts, flags);
        return slot;
    }

    public void releaseOutputBuffer(int index, boolean render) {
        releaseOutputIndex(index);
    }

    public void releaseOutputBuffer(int index, long renderTimestampNs) {
        releaseOutputIndex(index);
    }

    private void releaseOutputIndex(int index) {
        if (index < 0 || index >= OUTPUT_BUFFER_COUNT) return;
        outputBusy[index] = false;
        if (currentOutputBuffer == index) currentOutputBuffer = -1;
        if (asyncMode) {
            dispatchAsyncOutputs();
            notifyFreeInputIfNeeded();
        }
    }

    public void signalEndOfInputStream() {
        if (pendingCount < MAX_PENDING_OUTPUTS) {
            pendingPts[pendingTail] = 0;
            pendingFlags[pendingTail] = BUFFER_FLAG_END_OF_STREAM;
            pendingSize[pendingTail] = 0;
            pendingTail = (pendingTail + 1) % MAX_PENDING_OUTPUTS;
            pendingCount++;
            inputEosQueued = true;
        }
    }

    public android.media.MediaFormat getOutputFormat() { return outputFormat; }
    public android.media.MediaFormat getInputFormat() { return inputFormat; }
    public android.media.MediaFormat getOutputFormat(int index) { return outputFormat; }

    public java.nio.ByteBuffer[] getInputBuffers() { return inputBuffers; }
    public java.nio.ByteBuffer[] getOutputBuffers() { return outputBuffers; }

    public java.nio.ByteBuffer getInputBuffer(int index) {
        if (inputBuffers == null || index < 0 || index >= inputBuffers.length) return null;
        return inputBuffers[index];
    }

    public android.media.Image getInputImage(int index) { return null; }

    public java.nio.ByteBuffer getOutputBuffer(int index) {
        if (outputBuffers == null || index < 0 || index >= outputBuffers.length) return null;
        return outputBuffers[index];
    }

    public android.media.Image getOutputImage(int index) { return null; }
    public android.media.MediaCodec.OutputFrame getOutputFrame(int index) { return null; }
    public void setVideoScalingMode(int mode) {}
    public void setAudioPresentation(android.media.AudioPresentation presentation) {}
    public java.lang.String getName() { return codecName; }
    public java.lang.String getCanonicalName() { return codecName; }
    public android.os.PersistableBundle getMetrics() { return null; }
    public void setParameters(android.os.Bundle params) {}
    public void setCallback(android.media.MediaCodec.Callback callback, android.os.Handler handler) {
        asyncCallback = callback;
        asyncHandler = handler != null ? handler : new android.os.Handler(android.os.Looper.getMainLooper());
        asyncMode = callback != null;
    }
    public void setCallback(android.media.MediaCodec.Callback callback) {
        setCallback(callback, null);
    }
    public void setOnFirstTunnelFrameReadyListener(android.os.Handler handler,
            android.media.MediaCodec.OnFirstTunnelFrameReadyListener listener) {}
    public void setOnFrameRenderedListener(android.media.MediaCodec.OnFrameRenderedListener listener,
            android.os.Handler handler) {}
    public java.util.List getSupportedVendorParameters() { return null; }
    public android.media.MediaCodec.ParameterDescriptor getParameterDescriptor(java.lang.String name) { return null; }
    public void subscribeToVendorParameters(java.util.List names) {}
    public void unsubscribeFromVendorParameters(java.util.List names) {}
    private void postInputAvailable(final int index) {
        final Callback cb = asyncCallback;
        final android.os.Handler h = asyncHandler;
        if (cb == null || h == null) return;
        h.post(new Runnable() {
            public void run() {
                cb.onInputBufferAvailable(MediaCodec.this, index);
            }
        });
    }

    private int busyOutputCount() {
        if (outputBusy == null) return 0;
        int c = 0;
        for (int i = 0; i < outputBusy.length; i++) if (outputBusy[i]) c++;
        return c;
    }

    private void notifyFreeInputIfNeeded() {
        if (!asyncMode || !started || asyncCallback == null || asyncHandler == null) return;
        if (inputBusy == null) return;
        if (pendingCount + busyOutputCount() >= MAX_PENDING_OUTPUTS / 2) return;
        for (int i = 0; i < INPUT_BUFFER_COUNT; i++) {
            if (!inputBusy[i]) {
                inputBusy[i] = true;
                postInputAvailable(i);
                return;
            }
        }
    }

    private void dispatchAsyncOutputs() {
        if (!asyncMode || !started || asyncCallback == null || asyncHandler == null) return;
        if (outputBuffers == null || outputBusy == null) return;
        while (pendingCount > 0) {
            int slot = -1;
            for (int i = 0; i < OUTPUT_BUFFER_COUNT; i++) {
                if (!outputBusy[i]) { slot = i; break; }
            }
            if (slot < 0) return;
            long pts = pendingPts[pendingHead];
            int flags = pendingFlags[pendingHead];
            int size = pendingSize[pendingHead];
            pendingHead = (pendingHead + 1) % MAX_PENDING_OUTPUTS;
            pendingCount--;
            outputBusy[slot] = true;
            ByteBuffer out = outputBuffers[slot];
            out.clear();
            out.limit(size);
            final Callback cb = asyncCallback;
            final android.os.Handler h = asyncHandler;
            if (!outputFormatReported) {
                outputFormatReported = true;
                final MediaFormat fmt = outputFormat;
                h.post(new Runnable() {
                    public void run() {
                        cb.onOutputFormatChanged(MediaCodec.this, fmt);
                    }
                });
            }
            final int outIndex = slot;
            final BufferInfo info = new BufferInfo();
            info.set(0, size, pts, flags);
            if (debugO < 8 || flags != 0 || size <= 8) { debugO++; android.util.Log.d("NestVmCodec", "out " + (codecInfo != null ? codecInfo.getName() : "?") + " slot=" + slot + " size=" + size + " pts=" + pts + " flags=" + flags); }
            h.post(new Runnable() {
                public void run() {
                    cb.onOutputBufferAvailable(MediaCodec.this, outIndex, info);
                }
            });
        }
    }

    public android.media.MediaCodecInfo getCodecInfo() { return codecInfo; }

    public final class BufferInfo {
        public int flags = 0;
        public int offset = 0;
        public long presentationTimeUs = 0L;
        public int size = 0;

        public BufferInfo() {
        }

        public void set(int newOffset, int newSize, long newTimeUs, int newFlags) {
            offset = newOffset;
            size = newSize;
            presentationTimeUs = newTimeUs;
            flags = newFlags;
        }
    }

    public class Callback {
        public Callback() {}
        public void onInputBufferAvailable(android.media.MediaCodec codec, int index) {}
        public void onOutputBufferAvailable(android.media.MediaCodec codec, int index,
                android.media.MediaCodec.BufferInfo info) {}
        public void onOutputBuffersAvailable(android.media.MediaCodec codec, int index,
                java.util.ArrayDeque deque) {}
        public void onError(android.media.MediaCodec codec, android.media.MediaCodec.CodecException e) {}
        public void onCryptoError(android.media.MediaCodec codec, android.media.MediaCodec.CryptoException e) {}
        public void onOutputFormatChanged(android.media.MediaCodec codec, android.media.MediaFormat format) {}
    }

    public final class CodecException extends java.lang.IllegalStateException {
        public static final int ERROR_INSUFFICIENT_RESOURCE = 1100;
        public static final int ERROR_RECLAIMED = 1101;
        public CodecException() {}
        public boolean isTransient() { return false; }
        public boolean isRecoverable() { return false; }
        public int getErrorCode() { return 0; }
        public java.lang.String getDiagnosticInfo() { return null; }
    }

    public final class CryptoException extends java.lang.RuntimeException implements android.media.MediaDrmThrowable {
        public static final int ERROR_FRAME_TOO_LARGE = 8;
        public static final int ERROR_INSUFFICIENT_OUTPUT_PROTECTION = 4;
        public static final int ERROR_INSUFFICIENT_SECURITY = 7;
        public static final int ERROR_KEY_EXPIRED = 2;
        public static final int ERROR_LOST_STATE = 9;
        public static final int ERROR_NO_KEY = 1;
        public static final int ERROR_RESOURCE_BUSY = 3;
        public static final int ERROR_SESSION_NOT_OPENED = 5;
        public static final int ERROR_UNSUPPORTED_OPERATION = 6;
        public CryptoException() {}
        public CryptoException(int errorCode, java.lang.String detailMessage) {}
        public int getErrorCode() { return 0; }
        public android.media.MediaCodec.CryptoInfo getCryptoInfo() { return null; }
        public int getVendorError() { return 0; }
    }

    public static final class CryptoInfo {
        public byte[] iv;
        public byte[] key;
        public int mode;
        public int[] numBytesOfClearData;
        public int[] numBytesOfEncryptedData;
        public int numSubSamples;
        public int encryptedBlocks;
        public int clearBlocks;
        public Pattern pattern;

        public CryptoInfo() {}

        public static final class Pattern {
            private int encryptBlocks;
            private int skipBlocks;
            public Pattern(int blocksToEncrypt, int blocksToSkip) {
                encryptBlocks = blocksToEncrypt;
                skipBlocks = blocksToSkip;
            }
            public int getEncryptBlocks() { return encryptBlocks; }
            public int getSkipBlocks() { return skipBlocks; }
            public void set(int blocksToEncrypt, int blocksToSkip) {
                encryptBlocks = blocksToEncrypt;
                skipBlocks = blocksToSkip;
            }
        }

        public void set(int newNumSubSamples, int[] newNumBytesOfClearData,
                int[] newNumBytesOfEncryptedData, byte[] newKey, byte[] newIV, int newMode) {
            numSubSamples = newNumSubSamples;
            numBytesOfClearData = newNumBytesOfClearData;
            numBytesOfEncryptedData = newNumBytesOfEncryptedData;
            key = newKey;
            iv = newIV;
            mode = newMode;
        }

        public void setPattern(Pattern newPattern) { pattern = newPattern; }
        public void setIv(byte[] newIv) { iv = newIv; }
    }

    public class IncompatibleWithBlockModelException extends java.lang.RuntimeException {
        public IncompatibleWithBlockModelException() {}
    }

    public class InvalidBufferFlagsException extends java.lang.RuntimeException {
        public InvalidBufferFlagsException() {}
    }

    public final class LinearBlock {
        public LinearBlock() {}
        public boolean isMappable() { return false; }
        public boolean isSafeToWrite() { return false; }
        public java.nio.ByteBuffer map() { return null; }
        public void close() {}
    }

    public final class MetricsConstants {
        public static final java.lang.String CODEC = "android.media.mediacodec.codec";
        public static final java.lang.String MIME_TYPE = "android.media.mediacodec.mime";
        public static final java.lang.String MODE = "android.media.mediacodec.mode";
        public static final java.lang.String SECURE = "android.media.mediacodec.secure";
        public MetricsConstants() {}
    }

    public interface OnFirstTunnelFrameReadyListener {
        void onFirstTunnelFrameReady(android.media.MediaCodec codec);
    }

    public interface OnFrameRenderedListener {
        void onFrameRendered(android.media.MediaCodec codec, long presentationTimeUs, long nanoTime);
    }

    public final class OutputFrame {
        public OutputFrame() {}
        public int getBufferIndex() { return 0; }
        public int getFlags() { return 0; }
        public long getPresentationTimeUs() { return 0L; }
        public android.media.MediaCodec.LinearBlock getLinearBlock() { return null; }
        public android.hardware.HardwareBuffer getHardwareBuffer() { return null; }
    }

    public class ParameterDescriptor {
        public ParameterDescriptor() {}
        public java.lang.String getName() { return null; }
        public int getType() { return 0; }
    }

    public final class QueueRequest {
        public QueueRequest() {}
        public void queueInputBuffer(int index, int offset, int size, long presentationTimeUs, int flags) {}
        public void queueSecureInputBuffer(int index, int offset, android.media.MediaCodec.CryptoInfo info,
                long presentationTimeUs, int flags) {}
        public void queueInputBuffers(int index, java.util.ArrayDeque deque) {}
        public void queueSecureInputBuffers(int index, java.util.ArrayDeque a, java.util.ArrayDeque b) {}
        public void setParameters(android.os.Bundle params) {}
    }
}
