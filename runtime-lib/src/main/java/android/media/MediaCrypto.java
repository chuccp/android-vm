package android.media;

/**
 * Guest 侧 android.media.MediaCrypto（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaCrypto {

    public MediaCrypto() {
    }

    public MediaCrypto(java.util.UUID a0, byte[] a1) {
    }

    public static boolean isCryptoSchemeSupported(java.util.UUID a0) {
        return false;
    }

    public boolean requiresSecureDecoderComponent(java.lang.String a0) {
        return false;
    }

    public void setMediaDrmSession(byte[] a0) {
    }

    public void finalize() {
    }

    public void release() {
    }
}
