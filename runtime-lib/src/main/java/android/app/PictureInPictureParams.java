package android.app;

/**
 * Guest 侧 android.app.PictureInPictureParams（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PictureInPictureParams implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public PictureInPictureParams() {
    }

    public android.util.Rational getAspectRatio() {
        return null;
    }

    public android.util.Rational getExpandedAspectRatio() {
        return null;
    }

    public java.util.List getActions() {
        return null;
    }

    public android.app.RemoteAction getCloseAction() {
        return null;
    }

    public android.graphics.Rect getSourceRectHint() {
        return null;
    }

    public boolean isAutoEnterEnabled() {
        return false;
    }

    public boolean isSeamlessResizeEnabled() {
        return false;
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public java.lang.CharSequence getSubtitle() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public class Builder {

        public Builder() {
        }

        public Builder(android.app.PictureInPictureParams a0) {
        }

        public android.app.PictureInPictureParams.Builder setAspectRatio(android.util.Rational a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setExpandedAspectRatio(android.util.Rational a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setActions(java.util.List a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setCloseAction(android.app.RemoteAction a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setSourceRectHint(android.graphics.Rect a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setAutoEnterEnabled(boolean a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setSeamlessResizeEnabled(boolean a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setTitle(java.lang.CharSequence a0) {
            return null;
        }

        public android.app.PictureInPictureParams.Builder setSubtitle(java.lang.CharSequence a0) {
            return null;
        }

        public android.app.PictureInPictureParams build() {
            return null;
        }
    }
}
