package android.media;

/**
 * Guest 侧 android.media.MediaCryptoException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaCryptoException extends java.lang.Exception implements android.media.MediaDrmThrowable {

    public MediaCryptoException() {
    }

    public MediaCryptoException(java.lang.String a0) {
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
