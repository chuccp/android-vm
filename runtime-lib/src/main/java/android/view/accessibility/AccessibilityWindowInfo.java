package android.view.accessibility;

/**
 * Guest 侧 android.view.accessibility.AccessibilityWindowInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class AccessibilityWindowInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int TYPE_ACCESSIBILITY_OVERLAY = 4;
    public static final int TYPE_APPLICATION = 1;
    public static final int TYPE_INPUT_METHOD = 2;
    public static final int TYPE_MAGNIFICATION_OVERLAY = 6;
    public static final int TYPE_SPLIT_SCREEN_DIVIDER = 5;
    public static final int TYPE_SYSTEM = 3;

    public AccessibilityWindowInfo() {
    }

    public AccessibilityWindowInfo(android.view.accessibility.AccessibilityWindowInfo a0) {
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public int getType() {
        return 0;
    }

    public int getLayer() {
        return 0;
    }

    public android.view.accessibility.AccessibilityNodeInfo getRoot() {
        return null;
    }

    public android.view.accessibility.AccessibilityNodeInfo getRoot(int a0) {
        return null;
    }

    public android.view.accessibility.AccessibilityNodeInfo getAnchor() {
        return null;
    }

    public boolean isInPictureInPictureMode() {
        return false;
    }

    public android.view.accessibility.AccessibilityWindowInfo getParent() {
        return null;
    }

    public int getId() {
        return 0;
    }

    public void getRegionInScreen(android.graphics.Region a0) {
    }

    public void getBoundsInScreen(android.graphics.Rect a0) {
    }

    public boolean isActive() {
        return false;
    }

    public boolean isFocused() {
        return false;
    }

    public boolean isAccessibilityFocused() {
        return false;
    }

    public int getChildCount() {
        return 0;
    }

    public android.view.accessibility.AccessibilityWindowInfo getChild(int a0) {
        return null;
    }

    public int getDisplayId() {
        return 0;
    }

    public long getTransitionTimeMillis() {
        return 0L;
    }

    public android.os.LocaleList getLocales() {
        return null;
    }

    public static android.view.accessibility.AccessibilityWindowInfo obtain() {
        return null;
    }

    public static android.view.accessibility.AccessibilityWindowInfo obtain(android.view.accessibility.AccessibilityWindowInfo a0) {
        return null;
    }

    public void recycle() {
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public int hashCode() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }
}
