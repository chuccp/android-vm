package android.content;

/**
 * Guest 侧 android.content.ContentProviderResult（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ContentProviderResult implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public java.lang.Integer count = null;
    public java.lang.Throwable exception = null;
    public android.os.Bundle extras = null;
    public android.net.Uri uri = null;

    public ContentProviderResult() {
    }

    public ContentProviderResult(android.net.Uri a0) {
    }

    public ContentProviderResult(int a0) {
    }

    public ContentProviderResult(android.os.Bundle a0) {
    }

    public ContentProviderResult(java.lang.Throwable a0) {
    }

    public ContentProviderResult(android.os.Parcel a0) {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }
}
