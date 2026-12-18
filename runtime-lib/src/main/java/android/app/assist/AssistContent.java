package android.app.assist;

/**
 * Guest 侧 android.app.assist.AssistContent（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AssistContent implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public AssistContent() {
    }

    public void setIntent(android.content.Intent a0) {
    }

    public android.content.Intent getIntent() {
        return null;
    }

    public boolean isAppProvidedIntent() {
        return false;
    }

    public void setClipData(android.content.ClipData a0) {
    }

    public android.content.ClipData getClipData() {
        return null;
    }

    public void setStructuredData(java.lang.String a0) {
    }

    public java.lang.String getStructuredData() {
        return null;
    }

    public void setWebUri(android.net.Uri a0) {
    }

    public android.net.Uri getWebUri() {
        return null;
    }

    public boolean isAppProvidedWebUri() {
        return false;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
