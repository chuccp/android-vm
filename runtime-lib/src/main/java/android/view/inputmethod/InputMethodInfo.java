package android.view.inputmethod;

/**
 * Guest 侧 android.view.inputmethod.InputMethodInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class InputMethodInfo implements android.os.Parcelable {

    public static final java.lang.String ACTION_STYLUS_HANDWRITING_SETTINGS = "android.view.inputmethod.action.STYLUS_HANDWRITING_SETTINGS";
    public static final android.os.Parcelable.Creator CREATOR = null;

    public InputMethodInfo() {
    }

    public InputMethodInfo(android.content.Context a0, android.content.pm.ResolveInfo a1) {
    }

    public InputMethodInfo(java.lang.String a0, java.lang.String a1, java.lang.CharSequence a2, java.lang.String a3) {
    }

    public java.lang.String getId() {
        return null;
    }

    public java.lang.String getPackageName() {
        return null;
    }

    public java.lang.String getServiceName() {
        return null;
    }

    public android.content.pm.ServiceInfo getServiceInfo() {
        return null;
    }

    public android.content.ComponentName getComponent() {
        return null;
    }

    public java.lang.CharSequence loadLabel(android.content.pm.PackageManager a0) {
        return null;
    }

    public android.graphics.drawable.Drawable loadIcon(android.content.pm.PackageManager a0) {
        return null;
    }

    public java.lang.String getSettingsActivity() {
        return null;
    }

    public int getSubtypeCount() {
        return 0;
    }

    public android.view.inputmethod.InputMethodSubtype getSubtypeAt(int a0) {
        return null;
    }

    public int getIsDefaultResourceId() {
        return 0;
    }

    public int getConfigChanges() {
        return 0;
    }

    public boolean supportsStylusHandwriting() {
        return false;
    }

    public boolean supportsConnectionlessStylusHandwriting() {
        return false;
    }

    public android.content.Intent createStylusHandwritingSettingsActivityIntent() {
        return null;
    }

    public void dump(android.util.Printer a0, java.lang.String a1) {
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public boolean suppressesSpellChecker() {
        return false;
    }

    public boolean shouldShowInInputMethodPicker() {
        return false;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int describeContents() {
        return 0;
    }
}
