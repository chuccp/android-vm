package android.media;

/**
 * Guest 侧 android.media.AudioPlaybackCaptureConfiguration（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class AudioPlaybackCaptureConfiguration {

    public AudioPlaybackCaptureConfiguration() {
    }

    public android.media.projection.MediaProjection getMediaProjection() {
        return null;
    }

    public int[] getMatchingUsages() {
        return null;
    }

    public int[] getMatchingUids() {
        return null;
    }

    public int[] getExcludeUsages() {
        return null;
    }

    public int[] getExcludeUids() {
        return null;
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(android.media.projection.MediaProjection a0) {
        }

        public android.media.AudioPlaybackCaptureConfiguration.Builder addMatchingUsage(int a0) {
            return null;
        }

        public android.media.AudioPlaybackCaptureConfiguration.Builder addMatchingUid(int a0) {
            return null;
        }

        public android.media.AudioPlaybackCaptureConfiguration.Builder excludeUsage(int a0) {
            return null;
        }

        public android.media.AudioPlaybackCaptureConfiguration.Builder excludeUid(int a0) {
            return null;
        }

        public android.media.AudioPlaybackCaptureConfiguration build() {
            return null;
        }
    }
}
