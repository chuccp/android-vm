package android.media;

/**
 * Guest 侧 android.media.MediaExtractor（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaExtractor {

    public static final int SAMPLE_FLAG_ENCRYPTED = 2;
    public static final int SAMPLE_FLAG_PARTIAL_FRAME = 4;
    public static final int SAMPLE_FLAG_SYNC = 1;
    public static final int SEEK_TO_CLOSEST_SYNC = 2;
    public static final int SEEK_TO_NEXT_SYNC = 1;
    public static final int SEEK_TO_PREVIOUS_SYNC = 0;

    public MediaExtractor() {
    }

    public void setDataSource(android.media.MediaDataSource a0) {
    }

    public void setDataSource(android.content.Context a0, android.net.Uri a1, java.util.Map a2) {
    }

    public void setDataSource(java.lang.String a0, java.util.Map a1) {
    }

    public void setDataSource(java.lang.String a0) {
    }

    public void setDataSource(android.content.res.AssetFileDescriptor a0) {
    }

    public void setDataSource(java.io.FileDescriptor a0) {
    }

    public void setDataSource(java.io.FileDescriptor a0, long a1, long a2) {
    }

    public void setMediaCas(android.media.MediaCas a0) {
    }

    public android.media.MediaExtractor.CasInfo getCasInfo(int a0) {
        return null;
    }

    public void finalize() {
    }

    public void release() {
    }

    public int getTrackCount() {
        return 0;
    }

    public android.media.DrmInitData getDrmInitData() {
        return null;
    }

    public java.util.List getAudioPresentations(int a0) {
        return null;
    }

    public java.util.Map getPsshInfo() {
        return null;
    }

    public android.media.MediaFormat getTrackFormat(int a0) {
        return null;
    }

    public void selectTrack(int a0) {
    }

    public void unselectTrack(int a0) {
    }

    public void seekTo(long a0, int a1) {
    }

    public boolean advance() {
        return false;
    }

    public int readSampleData(java.nio.ByteBuffer a0, int a1) {
        return 0;
    }

    public int getSampleTrackIndex() {
        return 0;
    }

    public long getSampleTime() {
        return 0L;
    }

    public long getSampleSize() {
        return 0L;
    }

    public int getSampleFlags() {
        return 0;
    }

    public boolean getSampleCryptoInfo(android.media.MediaCodec.CryptoInfo a0) {
        return false;
    }

    public long getCachedDuration() {
        return 0L;
    }

    public boolean hasCacheReachedEndOfStream() {
        return false;
    }

    public void setLogSessionId(android.media.metrics.LogSessionId a0) {
    }

    public android.media.metrics.LogSessionId getLogSessionId() {
        return null;
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public final class CasInfo {

        public CasInfo() {
        }

        public int getSystemId() {
            return 0;
        }

        public byte[] getPrivateData() {
            return null;
        }

        public android.media.MediaCas.Session getSession() {
            return null;
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String FORMAT = "android.media.mediaextractor.fmt";
        public static final java.lang.String MIME_TYPE = "android.media.mediaextractor.mime";
        public static final java.lang.String TRACKS = "android.media.mediaextractor.ntrk";

        public MetricsConstants() {
        }
    }
}
