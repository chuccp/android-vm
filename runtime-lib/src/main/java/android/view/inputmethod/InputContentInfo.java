package android.view.inputmethod;

/**
 * Guest 侧 android.view.inputmethod.InputContentInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class InputContentInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public InputContentInfo() {
    }

    public InputContentInfo(android.net.Uri a0, android.content.ClipDescription a1) {
    }

    public InputContentInfo(android.net.Uri a0, android.content.ClipDescription a1, android.net.Uri a2) {
    }

    public android.net.Uri getContentUri() {
        return null;
    }

    public android.content.ClipDescription getDescription() {
        return null;
    }

    public android.net.Uri getLinkUri() {
        return null;
    }

    public void requestPermission() {
    }

    public void releasePermission() {
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }
}
