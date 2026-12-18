package android.media;

/**
 * Guest 侧 android.media.MediaCodecList（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaCodecList {

    public static final int ALL_CODECS = 1;
    public static final int REGULAR_CODECS = 0;

    public MediaCodecList() {
    }

    public MediaCodecList(int a0) {
    }

    public static int getCodecCount() {
        return 0;
    }

    public static android.media.MediaCodecInfo getCodecInfoAt(int a0) {
        return null;
    }

    public android.media.MediaCodecInfo[] getCodecInfos() {
        return null;
    }

    public java.lang.String findDecoderForFormat(android.media.MediaFormat a0) {
        return null;
    }

    public java.lang.String findEncoderForFormat(android.media.MediaFormat a0) {
        return null;
    }
}
