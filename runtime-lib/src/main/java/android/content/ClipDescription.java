package android.content;

/**
 * Guest 侧 android.content.ClipDescription（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ClipDescription implements android.os.Parcelable {

    public static final int CLASSIFICATION_COMPLETE = 3;
    public static final int CLASSIFICATION_NOT_COMPLETE = 1;
    public static final int CLASSIFICATION_NOT_PERFORMED = 2;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final java.lang.String EXTRA_IS_REMOTE_DEVICE = "android.content.extra.IS_REMOTE_DEVICE";
    public static final java.lang.String EXTRA_IS_SENSITIVE = "android.content.extra.IS_SENSITIVE";
    public static final java.lang.String MIMETYPE_TEXT_HTML = "text/html";
    public static final java.lang.String MIMETYPE_TEXT_INTENT = "text/vnd.android.intent";
    public static final java.lang.String MIMETYPE_TEXT_PLAIN = "text/plain";
    public static final java.lang.String MIMETYPE_TEXT_URILIST = "text/uri-list";
    public static final java.lang.String MIMETYPE_UNKNOWN = "application/octet-stream";

    public ClipDescription() {
    }

    public ClipDescription(java.lang.CharSequence a0, java.lang.String[] a1) {
    }

    public ClipDescription(android.content.ClipDescription a0) {
    }

    public static boolean compareMimeTypes(java.lang.String a0, java.lang.String a1) {
        return false;
    }

    public long getTimestamp() {
        return 0L;
    }

    public java.lang.CharSequence getLabel() {
        return null;
    }

    public boolean hasMimeType(java.lang.String a0) {
        return false;
    }

    public java.lang.String[] filterMimeTypes(java.lang.String a0) {
        return null;
    }

    public int getMimeTypeCount() {
        return 0;
    }

    public java.lang.String getMimeType(int a0) {
        return null;
    }

    public android.os.PersistableBundle getExtras() {
        return null;
    }

    public void setExtras(android.os.PersistableBundle a0) {
    }

    public boolean isStyledText() {
        return false;
    }

    public float getConfidenceScore(java.lang.String a0) {
        return 0.0f;
    }

    public int getClassificationStatus() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
