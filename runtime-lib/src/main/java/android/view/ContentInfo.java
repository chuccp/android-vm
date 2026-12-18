package android.view;

/**
 * Guest 侧 android.view.ContentInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ContentInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int FLAG_CONVERT_TO_PLAIN_TEXT = 1;
    public static final int SOURCE_APP = 0;
    public static final int SOURCE_AUTOFILL = 4;
    public static final int SOURCE_CLIPBOARD = 1;
    public static final int SOURCE_DRAG_AND_DROP = 3;
    public static final int SOURCE_INPUT_METHOD = 2;
    public static final int SOURCE_PROCESS_TEXT = 5;

    public ContentInfo() {
    }

    public java.lang.String toString() {
        return null;
    }

    public android.content.ClipData getClip() {
        return null;
    }

    public int getSource() {
        return 0;
    }

    public int getFlags() {
        return 0;
    }

    public android.net.Uri getLinkUri() {
        return null;
    }

    public android.os.Bundle getExtras() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(android.view.ContentInfo a0) {
        }

        public Builder(android.content.ClipData a0, int a1) {
        }

        public android.view.ContentInfo.Builder setClip(android.content.ClipData a0) {
            return null;
        }

        public android.view.ContentInfo.Builder setSource(int a0) {
            return null;
        }

        public android.view.ContentInfo.Builder setFlags(int a0) {
            return null;
        }

        public android.view.ContentInfo.Builder setLinkUri(android.net.Uri a0) {
            return null;
        }

        public android.view.ContentInfo.Builder setExtras(android.os.Bundle a0) {
            return null;
        }

        public android.view.ContentInfo build() {
            return null;
        }
    }
}
