package android.app;

/**
 * Guest 侧 android.app.ForegroundServiceStartNotAllowedException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ForegroundServiceStartNotAllowedException extends android.app.ServiceStartNotAllowedException implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public ForegroundServiceStartNotAllowedException(java.lang.String a0) {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
