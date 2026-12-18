package android.media;

/**
 * Guest 侧 android.media.MediaDataSource（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaDataSource implements java.io.Closeable {

    public MediaDataSource() {
    }

    public int readAt(long a0, byte[] a1, int a2, int a3) {
        return 0;
    }

    public long getSize() {
        return 0L;
    }

    public void close() {
    }
}
