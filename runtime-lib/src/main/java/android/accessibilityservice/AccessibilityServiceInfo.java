package android.accessibilityservice;

/**
 * Guest 侧 android.accessibilityservice.AccessibilityServiceInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AccessibilityServiceInfo implements android.os.Parcelable {

    public static final int CAPABILITY_CAN_CONTROL_MAGNIFICATION = 16;
    public static final int CAPABILITY_CAN_PERFORM_GESTURES = 32;
    public static final int CAPABILITY_CAN_REQUEST_ENHANCED_WEB_ACCESSIBILITY = 4;
    public static final int CAPABILITY_CAN_REQUEST_FILTER_KEY_EVENTS = 8;
    public static final int CAPABILITY_CAN_REQUEST_FINGERPRINT_GESTURES = 64;
    public static final int CAPABILITY_CAN_REQUEST_TOUCH_EXPLORATION = 2;
    public static final int CAPABILITY_CAN_RETRIEVE_WINDOW_CONTENT = 1;
    public static final int CAPABILITY_CAN_TAKE_SCREENSHOT = 128;
    public static final android.os.Parcelable.Creator CREATOR = null;
    public static final int DEFAULT = 1;
    public static final int FEEDBACK_ALL_MASK = -1;
    public static final int FEEDBACK_AUDIBLE = 4;
    public static final int FEEDBACK_BRAILLE = 32;
    public static final int FEEDBACK_GENERIC = 16;
    public static final int FEEDBACK_HAPTIC = 2;
    public static final int FEEDBACK_SPOKEN = 1;
    public static final int FEEDBACK_VISUAL = 8;
    public static final int FLAG_ENABLE_ACCESSIBILITY_VOLUME = 128;
    public static final int FLAG_INCLUDE_NOT_IMPORTANT_VIEWS = 2;
    public static final int FLAG_INPUT_METHOD_EDITOR = 32768;
    public static final int FLAG_REPORT_VIEW_IDS = 16;
    public static final int FLAG_REQUEST_2_FINGER_PASSTHROUGH = 8192;
    public static final int FLAG_REQUEST_ACCESSIBILITY_BUTTON = 256;
    public static final int FLAG_REQUEST_ENHANCED_WEB_ACCESSIBILITY = 8;
    public static final int FLAG_REQUEST_FILTER_KEY_EVENTS = 32;
    public static final int FLAG_REQUEST_FINGERPRINT_GESTURES = 512;
    public static final int FLAG_REQUEST_MULTI_FINGER_GESTURES = 4096;
    public static final int FLAG_REQUEST_SHORTCUT_WARNING_DIALOG_SPOKEN_FEEDBACK = 1024;
    public static final int FLAG_REQUEST_TOUCH_EXPLORATION_MODE = 4;
    public static final int FLAG_RETRIEVE_INTERACTIVE_WINDOWS = 64;
    public static final int FLAG_SEND_MOTION_EVENTS = 16384;
    public static final int FLAG_SERVICE_HANDLES_DOUBLE_TAP = 2048;
    public int eventTypes = 0;
    public int feedbackType = 0;
    public int flags = 0;
    public long notificationTimeout = 0L;
    public java.lang.String[] packageNames = null;

    public AccessibilityServiceInfo() {
    }

    public java.lang.String getId() {
        return null;
    }

    public android.content.pm.ResolveInfo getResolveInfo() {
        return null;
    }

    public java.lang.String getSettingsActivityName() {
        return null;
    }

    public java.lang.String getTileServiceName() {
        return null;
    }

    public boolean getCanRetrieveWindowContent() {
        return false;
    }

    public int getCapabilities() {
        return 0;
    }

    public int getMotionEventSources() {
        return 0;
    }

    public void setMotionEventSources(int a0) {
    }

    public java.lang.CharSequence loadSummary(android.content.pm.PackageManager a0) {
        return null;
    }

    public java.lang.CharSequence loadIntro(android.content.pm.PackageManager a0) {
        return null;
    }

    public java.lang.String getDescription() {
        return null;
    }

    public java.lang.String loadDescription(android.content.pm.PackageManager a0) {
        return null;
    }

    public void setNonInteractiveUiTimeoutMillis(int a0) {
    }

    public int getNonInteractiveUiTimeoutMillis() {
        return 0;
    }

    public void setInteractiveUiTimeoutMillis(int a0) {
    }

    public int getInteractiveUiTimeoutMillis() {
        return 0;
    }

    public boolean isAccessibilityTool() {
        return false;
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

    public static java.lang.String feedbackTypeToString(int a0) {
        return null;
    }

    public static java.lang.String flagToString(int a0) {
        return null;
    }

    public static java.lang.String capabilityToString(int a0) {
        return null;
    }
}
