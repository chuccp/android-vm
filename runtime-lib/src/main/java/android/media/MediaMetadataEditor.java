package android.media;

/**
 * Guest 侧 android.media.MediaMetadataEditor（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaMetadataEditor {

    public static final int BITMAP_KEY_ARTWORK = 100;
    public static final int RATING_KEY_BY_OTHERS = 101;
    public static final int RATING_KEY_BY_USER = 268435457;

    public MediaMetadataEditor() {
    }

    public void apply() {
    }

    public void clear() {
    }

    public void addEditableKey(int a0) {
    }

    public void removeEditableKeys() {
    }

    public int[] getEditableKeys() {
        return null;
    }

    public android.media.MediaMetadataEditor putString(int a0, java.lang.String a1) {
        return null;
    }

    public android.media.MediaMetadataEditor putLong(int a0, long a1) {
        return null;
    }

    public android.media.MediaMetadataEditor putBitmap(int a0, android.graphics.Bitmap a1) {
        return null;
    }

    public android.media.MediaMetadataEditor putObject(int a0, java.lang.Object a1) {
        return null;
    }

    public long getLong(int a0, long a1) {
        return 0L;
    }

    public java.lang.String getString(int a0, java.lang.String a1) {
        return null;
    }

    public android.graphics.Bitmap getBitmap(int a0, android.graphics.Bitmap a1) {
        return null;
    }

    public java.lang.Object getObject(int a0, java.lang.Object a1) {
        return null;
    }
}
