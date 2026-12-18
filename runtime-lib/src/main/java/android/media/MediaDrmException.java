package android.media;

/**
 * Guest 侧 android.media.MediaDrmException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaDrmException extends java.lang.Exception implements android.media.MediaDrmThrowable {

    public MediaDrmException() {
    }

    public MediaDrmException(java.lang.String a0) {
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
