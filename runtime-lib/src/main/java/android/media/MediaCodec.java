package android.media;

/**
 * Guest 侧 android.media.MediaCodec（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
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

    public MediaCodec() {
    }

    public static android.media.MediaCodec createDecoderByType(java.lang.String a0) {
        return null;
    }

    public static android.media.MediaCodec createEncoderByType(java.lang.String a0) {
        return null;
    }

    public static android.media.MediaCodec createByCodecName(java.lang.String a0) {
        return null;
    }

    public void finalize() {
    }

    public void reset() {
    }

    public void release() {
    }

    public void configure(android.media.MediaFormat a0, android.view.Surface a1, android.media.MediaCrypto a2, int a3) {
    }

    public void configure(android.media.MediaFormat a0, android.view.Surface a1, int a2, android.media.MediaDescrambler a3) {
    }

    public void setOutputSurface(android.view.Surface a0) {
    }

    public void detachOutputSurface() {
    }

    public static android.view.Surface createPersistentInputSurface() {
        return null;
    }

    public void setInputSurface(android.view.Surface a0) {
    }

    public android.view.Surface createInputSurface() {
        return null;
    }

    public void start() {
    }

    public void stop() {
    }

    public void flush() {
    }

    public void queueInputBuffer(int a0, int a1, int a2, long a3, int a4) {
    }

    public void queueInputBuffers(int a0, java.util.ArrayDeque a1) {
    }

    public void queueSecureInputBuffer(int a0, int a1, android.media.MediaCodec.CryptoInfo a2, long a3, int a4) {
    }

    public void queueSecureInputBuffers(int a0, java.util.ArrayDeque a1, java.util.ArrayDeque a2) {
    }

    public int dequeueInputBuffer(long a0) {
        return 0;
    }

    public static android.media.Image mapHardwareBuffer(android.hardware.HardwareBuffer a0) {
        return null;
    }

    public android.media.MediaCodec.QueueRequest getQueueRequest(int a0) {
        return null;
    }

    public int dequeueOutputBuffer(android.media.MediaCodec.BufferInfo a0, long a1) {
        return 0;
    }

    public void releaseOutputBuffer(int a0, boolean a1) {
    }

    public void releaseOutputBuffer(int a0, long a1) {
    }

    public void signalEndOfInputStream() {
    }

    public android.media.MediaFormat getOutputFormat() {
        return null;
    }

    public android.media.MediaFormat getInputFormat() {
        return null;
    }

    public android.media.MediaFormat getOutputFormat(int a0) {
        return null;
    }

    public java.nio.ByteBuffer[] getInputBuffers() {
        return null;
    }

    public java.nio.ByteBuffer[] getOutputBuffers() {
        return null;
    }

    public java.nio.ByteBuffer getInputBuffer(int a0) {
        return null;
    }

    public android.media.Image getInputImage(int a0) {
        return null;
    }

    public java.nio.ByteBuffer getOutputBuffer(int a0) {
        return null;
    }

    public android.media.Image getOutputImage(int a0) {
        return null;
    }

    public android.media.MediaCodec.OutputFrame getOutputFrame(int a0) {
        return null;
    }

    public void setVideoScalingMode(int a0) {
    }

    public void setAudioPresentation(android.media.AudioPresentation a0) {
    }

    public java.lang.String getName() {
        return null;
    }

    public java.lang.String getCanonicalName() {
        return null;
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public void setParameters(android.os.Bundle a0) {
    }

    public void setCallback(android.media.MediaCodec.Callback a0, android.os.Handler a1) {
    }

    public void setCallback(android.media.MediaCodec.Callback a0) {
    }

    public void setOnFirstTunnelFrameReadyListener(android.os.Handler a0, android.media.MediaCodec.OnFirstTunnelFrameReadyListener a1) {
    }

    public void setOnFrameRenderedListener(android.media.MediaCodec.OnFrameRenderedListener a0, android.os.Handler a1) {
    }

    public java.util.List getSupportedVendorParameters() {
        return null;
    }

    public android.media.MediaCodec.ParameterDescriptor getParameterDescriptor(java.lang.String a0) {
        return null;
    }

    public void subscribeToVendorParameters(java.util.List a0) {
    }

    public void unsubscribeFromVendorParameters(java.util.List a0) {
    }

    public android.media.MediaCodecInfo getCodecInfo() {
        return null;
    }

    public final class BufferInfo {

        public int flags = 0;
        public int offset = 0;
        public long presentationTimeUs = 0L;
        public int size = 0;

        public BufferInfo() {
        }

        public void set(int a0, int a1, long a2, int a3) {
        }
    }

    public class Callback {

        public Callback() {
        }

        public void onInputBufferAvailable(android.media.MediaCodec a0, int a1) {
        }

        public void onOutputBufferAvailable(android.media.MediaCodec a0, int a1, android.media.MediaCodec.BufferInfo a2) {
        }

        public void onOutputBuffersAvailable(android.media.MediaCodec a0, int a1, java.util.ArrayDeque a2) {
        }

        public void onError(android.media.MediaCodec a0, android.media.MediaCodec.CodecException a1) {
        }

        public void onCryptoError(android.media.MediaCodec a0, android.media.MediaCodec.CryptoException a1) {
        }

        public void onOutputFormatChanged(android.media.MediaCodec a0, android.media.MediaFormat a1) {
        }
    }

    public final class CodecException extends java.lang.IllegalStateException {

        public static final int ERROR_INSUFFICIENT_RESOURCE = 1100;
        public static final int ERROR_RECLAIMED = 1101;

        public CodecException() {
        }

        public boolean isTransient() {
            return false;
        }

        public boolean isRecoverable() {
            return false;
        }

        public int getErrorCode() {
            return 0;
        }

        public java.lang.String getDiagnosticInfo() {
            return null;
        }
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

        public CryptoException() {
        }

        public CryptoException(int a0, java.lang.String a1) {
        }

        public int getErrorCode() {
            return 0;
        }

        public android.media.MediaCodec.CryptoInfo getCryptoInfo() {
            return null;
        }

        public int getVendorError() {
            return 0;
        }

        public int getOemError() {
            return 0;
        }

        public int getErrorContext() {
            return 0;
        }
    }

    public final class CryptoInfo {

        public byte[] iv = null;
        public byte[] key = null;
        public int mode = 0;
        public int[] numBytesOfClearData = null;
        public int[] numBytesOfEncryptedData = null;
        public int numSubSamples = 0;

        public CryptoInfo() {
        }

        public void set(int a0, int[] a1, int[] a2, byte[] a3, byte[] a4, int a5) {
        }

        public android.media.MediaCodec.CryptoInfo.Pattern getPattern() {
            return null;
        }

        public void setPattern(android.media.MediaCodec.CryptoInfo.Pattern a0) {
        }

        public java.lang.String toString() {
            return null;
        }

        public final class Pattern {

            public Pattern() {
            }

            public Pattern(int a0, int a1) {
            }

            public void set(int a0, int a1) {
            }

            public int getSkipBlocks() {
                return 0;
            }

            public int getEncryptBlocks() {
                return 0;
            }
        }
    }

    public class IncompatibleWithBlockModelException extends java.lang.RuntimeException {

        public IncompatibleWithBlockModelException() {
        }

        public IncompatibleWithBlockModelException(android.media.MediaCodec a0) {
        }
    }

    public class InvalidBufferFlagsException extends java.lang.RuntimeException {

        public InvalidBufferFlagsException() {
        }

        public InvalidBufferFlagsException(android.media.MediaCodec a0) {
        }
    }

    public final class LinearBlock {

        public LinearBlock() {
        }

        public boolean isMappable() {
            return false;
        }

        public java.nio.ByteBuffer map() {
            return null;
        }

        public void recycle() {
        }

        public void finalize() {
        }

        public static boolean isCodecCopyFreeCompatible(java.lang.String[] a0) {
            return false;
        }

        public static android.media.MediaCodec.LinearBlock obtain(int a0, java.lang.String[] a1) {
            return null;
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String CODEC = "android.media.mediacodec.codec";
        public static final java.lang.String ENCODER = "android.media.mediacodec.encoder";
        public static final java.lang.String HEIGHT = "android.media.mediacodec.height";
        public static final java.lang.String MIME_TYPE = "android.media.mediacodec.mime";
        public static final java.lang.String MODE = "android.media.mediacodec.mode";
        public static final java.lang.String MODE_AUDIO = "audio";
        public static final java.lang.String MODE_VIDEO = "video";
        public static final java.lang.String ROTATION = "android.media.mediacodec.rotation";
        public static final java.lang.String SECURE = "android.media.mediacodec.secure";
        public static final java.lang.String WIDTH = "android.media.mediacodec.width";

        public MetricsConstants() {
        }
    }

    public interface OnFirstTunnelFrameReadyListener {

        default void onFirstTunnelFrameReady(android.media.MediaCodec a0) {
        }
    }

    public interface OnFrameRenderedListener {

        default void onFrameRendered(android.media.MediaCodec a0, long a1, long a2) {
        }
    }

    public final class OutputFrame {

        public OutputFrame() {
        }

        public android.media.MediaCodec.LinearBlock getLinearBlock() {
            return null;
        }

        public android.hardware.HardwareBuffer getHardwareBuffer() {
            return null;
        }

        public long getPresentationTimeUs() {
            return 0L;
        }

        public int getFlags() {
            return 0;
        }

        public java.util.ArrayDeque getBufferInfos() {
            return null;
        }

        public android.media.MediaFormat getFormat() {
            return null;
        }

        public java.util.Set getChangedKeys() {
            return null;
        }
    }

    public class ParameterDescriptor {

        public ParameterDescriptor() {
        }

        public java.lang.String getName() {
            return null;
        }

        public int getType() {
            return 0;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }

    public final class QueueRequest {

        public QueueRequest() {
        }

        public QueueRequest(android.media.MediaCodec a0) {
        }

        public android.media.MediaCodec.QueueRequest setLinearBlock(android.media.MediaCodec.LinearBlock a0, int a1, int a2) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setMultiFrameLinearBlock(android.media.MediaCodec.LinearBlock a0, java.util.ArrayDeque a1) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setEncryptedLinearBlock(android.media.MediaCodec.LinearBlock a0, int a1, int a2, android.media.MediaCodec.CryptoInfo a3) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setMultiFrameEncryptedLinearBlock(android.media.MediaCodec.LinearBlock a0, java.util.ArrayDeque a1, java.util.ArrayDeque a2) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setHardwareBuffer(android.hardware.HardwareBuffer a0) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setPresentationTimeUs(long a0) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setFlags(int a0) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setIntegerParameter(java.lang.String a0, int a1) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setLongParameter(java.lang.String a0, long a1) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setFloatParameter(java.lang.String a0, float a1) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setByteBufferParameter(java.lang.String a0, java.nio.ByteBuffer a1) {
            return null;
        }

        public android.media.MediaCodec.QueueRequest setStringParameter(java.lang.String a0, java.lang.String a1) {
            return null;
        }

        public void queue() {
        }
    }
}
