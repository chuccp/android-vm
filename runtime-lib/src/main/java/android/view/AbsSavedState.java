package android.view;

/**
 * Guest 侧 android.view.AbsSavedState（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AbsSavedState implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final android.view.AbsSavedState EMPTY_STATE = null;

    public AbsSavedState() {
    }

    public AbsSavedState(android.os.Parcelable a0) {
    }

    public AbsSavedState(android.os.Parcel a0) {
    }

    public AbsSavedState(android.os.Parcel a0, java.lang.ClassLoader a1) {
    }

    public android.os.Parcelable getSuperState() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
