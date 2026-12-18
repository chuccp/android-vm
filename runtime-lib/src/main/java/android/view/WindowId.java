package android.view;

/**
 * Guest 侧 android.view.WindowId（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WindowId implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public WindowId() {
    }

    public boolean isFocused() {
        return false;
    }

    public void registerFocusObserver(android.view.WindowId.FocusObserver a0) {
    }

    public void unregisterFocusObserver(android.view.WindowId.FocusObserver a0) {
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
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

    public class FocusObserver {

        public FocusObserver() {
        }

        public void onFocusGained(android.view.WindowId a0) {
        }

        public void onFocusLost(android.view.WindowId a0) {
        }
    }
}
