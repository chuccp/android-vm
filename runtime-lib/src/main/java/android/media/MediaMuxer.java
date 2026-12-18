package android.media;

/**
 * Guest 侧 android.media.MediaMuxer（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaMuxer {

    public MediaMuxer() {
    }

    public MediaMuxer(java.lang.String a0, int a1) {
    }

    public MediaMuxer(java.io.FileDescriptor a0, int a1) {
    }

    public void setOrientationHint(int a0) {
    }

    public void setLocation(float a0, float a1) {
    }

    public void start() {
    }

    public void stop() {
    }

    public void finalize() {
    }

    public int addTrack(android.media.MediaFormat a0) {
        return 0;
    }

    public void writeSampleData(int a0, java.nio.ByteBuffer a1, android.media.MediaCodec.BufferInfo a2) {
    }

    public void release() {
    }

    public final class OutputFormat {

        public static final int MUXER_OUTPUT_3GPP = 2;
        public static final int MUXER_OUTPUT_HEIF = 3;
        public static final int MUXER_OUTPUT_MPEG_4 = 0;
        public static final int MUXER_OUTPUT_OGG = 4;
        public static final int MUXER_OUTPUT_WEBM = 1;

        public OutputFormat() {
        }
    }
}
