package android.accessibilityservice;

/**
 * Guest 侧 android.accessibilityservice.AccessibilityService（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AccessibilityService extends android.app.Service {

    public static final int ERROR_TAKE_SCREENSHOT_INTERNAL_ERROR = 1;
    public static final int ERROR_TAKE_SCREENSHOT_INTERVAL_TIME_SHORT = 3;
    public static final int ERROR_TAKE_SCREENSHOT_INVALID_DISPLAY = 4;
    public static final int ERROR_TAKE_SCREENSHOT_INVALID_WINDOW = 5;
    public static final int ERROR_TAKE_SCREENSHOT_NO_ACCESSIBILITY_ACCESS = 2;
    public static final int ERROR_TAKE_SCREENSHOT_SECURE_WINDOW = 6;
    public static final int GESTURE_2_FINGER_DOUBLE_TAP = 20;
    public static final int GESTURE_2_FINGER_DOUBLE_TAP_AND_HOLD = 40;
    public static final int GESTURE_2_FINGER_SINGLE_TAP = 19;
    public static final int GESTURE_2_FINGER_SWIPE_DOWN = 26;
    public static final int GESTURE_2_FINGER_SWIPE_LEFT = 27;
    public static final int GESTURE_2_FINGER_SWIPE_RIGHT = 28;
    public static final int GESTURE_2_FINGER_SWIPE_UP = 25;
    public static final int GESTURE_2_FINGER_TRIPLE_TAP = 21;
    public static final int GESTURE_2_FINGER_TRIPLE_TAP_AND_HOLD = 43;
    public static final int GESTURE_3_FINGER_DOUBLE_TAP = 23;
    public static final int GESTURE_3_FINGER_DOUBLE_TAP_AND_HOLD = 41;
    public static final int GESTURE_3_FINGER_SINGLE_TAP = 22;
    public static final int GESTURE_3_FINGER_SINGLE_TAP_AND_HOLD = 44;
    public static final int GESTURE_3_FINGER_SWIPE_DOWN = 30;
    public static final int GESTURE_3_FINGER_SWIPE_LEFT = 31;
    public static final int GESTURE_3_FINGER_SWIPE_RIGHT = 32;
    public static final int GESTURE_3_FINGER_SWIPE_UP = 29;
    public static final int GESTURE_3_FINGER_TRIPLE_TAP = 24;
    public static final int GESTURE_3_FINGER_TRIPLE_TAP_AND_HOLD = 45;
    public static final int GESTURE_4_FINGER_DOUBLE_TAP = 38;
    public static final int GESTURE_4_FINGER_DOUBLE_TAP_AND_HOLD = 42;
    public static final int GESTURE_4_FINGER_SINGLE_TAP = 37;
    public static final int GESTURE_4_FINGER_SWIPE_DOWN = 34;
    public static final int GESTURE_4_FINGER_SWIPE_LEFT = 35;
    public static final int GESTURE_4_FINGER_SWIPE_RIGHT = 36;
    public static final int GESTURE_4_FINGER_SWIPE_UP = 33;
    public static final int GESTURE_4_FINGER_TRIPLE_TAP = 39;
    public static final int GESTURE_DOUBLE_TAP = 17;
    public static final int GESTURE_DOUBLE_TAP_AND_HOLD = 18;
    public static final int GESTURE_SWIPE_DOWN = 2;
    public static final int GESTURE_SWIPE_DOWN_AND_LEFT = 15;
    public static final int GESTURE_SWIPE_DOWN_AND_RIGHT = 16;
    public static final int GESTURE_SWIPE_DOWN_AND_UP = 8;
    public static final int GESTURE_SWIPE_LEFT = 3;
    public static final int GESTURE_SWIPE_LEFT_AND_DOWN = 10;
    public static final int GESTURE_SWIPE_LEFT_AND_RIGHT = 5;
    public static final int GESTURE_SWIPE_LEFT_AND_UP = 9;
    public static final int GESTURE_SWIPE_RIGHT = 4;
    public static final int GESTURE_SWIPE_RIGHT_AND_DOWN = 12;
    public static final int GESTURE_SWIPE_RIGHT_AND_LEFT = 6;
    public static final int GESTURE_SWIPE_RIGHT_AND_UP = 11;
    public static final int GESTURE_SWIPE_UP = 1;
    public static final int GESTURE_SWIPE_UP_AND_DOWN = 7;
    public static final int GESTURE_SWIPE_UP_AND_LEFT = 13;
    public static final int GESTURE_SWIPE_UP_AND_RIGHT = 14;
    public static final int GESTURE_UNKNOWN = 0;
    public static final int GLOBAL_ACTION_ACCESSIBILITY_ALL_APPS = 14;
    public static final int GLOBAL_ACTION_ACCESSIBILITY_BUTTON = 11;
    public static final int GLOBAL_ACTION_ACCESSIBILITY_BUTTON_CHOOSER = 12;
    public static final int GLOBAL_ACTION_ACCESSIBILITY_SHORTCUT = 13;
    public static final int GLOBAL_ACTION_BACK = 1;
    public static final int GLOBAL_ACTION_DISMISS_NOTIFICATION_SHADE = 15;
    public static final int GLOBAL_ACTION_DPAD_CENTER = 20;
    public static final int GLOBAL_ACTION_DPAD_DOWN = 17;
    public static final int GLOBAL_ACTION_DPAD_LEFT = 18;
    public static final int GLOBAL_ACTION_DPAD_RIGHT = 19;
    public static final int GLOBAL_ACTION_DPAD_UP = 16;
    public static final int GLOBAL_ACTION_HOME = 2;
    public static final int GLOBAL_ACTION_KEYCODE_HEADSETHOOK = 10;
    public static final int GLOBAL_ACTION_LOCK_SCREEN = 8;
    public static final int GLOBAL_ACTION_NOTIFICATIONS = 4;
    public static final int GLOBAL_ACTION_POWER_DIALOG = 6;
    public static final int GLOBAL_ACTION_QUICK_SETTINGS = 5;
    public static final int GLOBAL_ACTION_RECENTS = 3;
    public static final int GLOBAL_ACTION_TAKE_SCREENSHOT = 9;
    public static final int GLOBAL_ACTION_TOGGLE_SPLIT_SCREEN = 7;
    public static final java.lang.String SERVICE_INTERFACE = "android.accessibilityservice.AccessibilityService";
    public static final java.lang.String SERVICE_META_DATA = "android.accessibilityservice";
    public static final int SHOW_MODE_AUTO = 0;
    public static final int SHOW_MODE_HIDDEN = 1;
    public static final int SHOW_MODE_IGNORE_HARD_KEYBOARD = 2;

    public AccessibilityService() {
    }

    public void onAccessibilityEvent(android.view.accessibility.AccessibilityEvent a0) {
    }

    public void onInterrupt() {
    }

    public void onServiceConnected() {
    }

    public boolean onGesture(int a0) {
        return false;
    }

    public boolean onGesture(android.accessibilityservice.AccessibilityGestureEvent a0) {
        return false;
    }

    public boolean onKeyEvent(android.view.KeyEvent a0) {
        return false;
    }

    public void onMotionEvent(android.view.MotionEvent a0) {
    }

    public java.util.List<android.view.accessibility.AccessibilityWindowInfo> getWindows() {
        return null;
    }

    public android.util.SparseArray<java.util.List<android.view.accessibility.AccessibilityWindowInfo>> getWindowsOnAllDisplays() {
        return null;
    }

    public android.view.accessibility.AccessibilityNodeInfo getRootInActiveWindow() {
        return null;
    }

    public android.view.accessibility.AccessibilityNodeInfo getRootInActiveWindow(int a0) {
        return null;
    }

    public void disableSelf() {
    }

    public android.content.Context createDisplayContext(android.view.Display a0) {
        return null;
    }

    public android.content.Context createWindowContext(int a0, android.os.Bundle a1) {
        return null;
    }

    public android.content.Context createWindowContext(android.view.Display a0, int a1, android.os.Bundle a2) {
        return null;
    }

    public android.accessibilityservice.AccessibilityService.MagnificationController getMagnificationController() {
        return null;
    }

    public android.accessibilityservice.FingerprintGestureController getFingerprintGestureController() {
        return null;
    }

    public boolean dispatchGesture(android.accessibilityservice.GestureDescription a0, android.accessibilityservice.AccessibilityService.GestureResultCallback a1, android.os.Handler a2) {
        return false;
    }

    public android.accessibilityservice.AccessibilityService.SoftKeyboardController getSoftKeyboardController() {
        return null;
    }

    public android.accessibilityservice.InputMethod onCreateInputMethod() {
        return null;
    }

    public android.accessibilityservice.InputMethod getInputMethod() {
        return null;
    }

    public android.accessibilityservice.AccessibilityButtonController getAccessibilityButtonController() {
        return null;
    }

    public android.accessibilityservice.AccessibilityButtonController getAccessibilityButtonController(int a0) {
        return null;
    }

    public boolean setCacheEnabled(boolean a0) {
        return false;
    }

    public boolean clearCachedSubtree(android.view.accessibility.AccessibilityNodeInfo a0) {
        return false;
    }

    public boolean clearCache() {
        return false;
    }

    public boolean isNodeInCache(android.view.accessibility.AccessibilityNodeInfo a0) {
        return false;
    }

    public boolean isCacheEnabled() {
        return false;
    }

    public void onSystemActionsChanged() {
    }

    public java.util.List<android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction> getSystemActions() {
        return null;
    }

    public boolean performGlobalAction(int a0) {
        return false;
    }

    public android.view.accessibility.AccessibilityNodeInfo findFocus(int a0) {
        return null;
    }

    public android.accessibilityservice.AccessibilityServiceInfo getServiceInfo() {
        return null;
    }

    public void setServiceInfo(android.accessibilityservice.AccessibilityServiceInfo a0) {
    }

    public java.lang.Object getSystemService(java.lang.String a0) {
        return null;
    }

    public void takeScreenshot(int a0, java.util.concurrent.Executor a1, android.accessibilityservice.AccessibilityService.TakeScreenshotCallback a2) {
    }

    public void takeScreenshotOfWindow(int a0, java.util.concurrent.Executor a1, android.accessibilityservice.AccessibilityService.TakeScreenshotCallback a2) {
    }

    public void setAccessibilityFocusAppearance(int a0, int a1) {
    }

    public android.os.IBinder onBind(android.content.Intent a0) {
        return null;
    }

    public void setGestureDetectionPassthroughRegion(int a0, android.graphics.Region a1) {
    }

    public void setTouchExplorationPassthroughRegion(int a0, android.graphics.Region a1) {
    }

    public void setAnimationScale(float a0) {
    }

    public android.accessibilityservice.TouchInteractionController getTouchInteractionController(int a0) {
        return null;
    }

    public void attachAccessibilityOverlayToDisplay(int a0, android.view.SurfaceControl a1) {
    }

    public void attachAccessibilityOverlayToWindow(int a0, android.view.SurfaceControl a1) {
    }

    public android.accessibilityservice.BrailleDisplayController getBrailleDisplayController() {
        return null;
    }

    public class GestureResultCallback {

        public GestureResultCallback() {
        }

        public void onCompleted(android.accessibilityservice.GestureDescription a0) {
        }

        public void onCancelled(android.accessibilityservice.GestureDescription a0) {
        }
    }

    public final class MagnificationController {

        public MagnificationController() {
        }

        public void addListener(android.accessibilityservice.AccessibilityService.MagnificationController.OnMagnificationChangedListener a0) {
        }

        public void addListener(android.accessibilityservice.AccessibilityService.MagnificationController.OnMagnificationChangedListener a0, android.os.Handler a1) {
        }

        public boolean removeListener(android.accessibilityservice.AccessibilityService.MagnificationController.OnMagnificationChangedListener a0) {
            return false;
        }

        public android.accessibilityservice.MagnificationConfig getMagnificationConfig() {
            return null;
        }

        public float getScale() {
            return 0.0f;
        }

        public float getCenterX() {
            return 0.0f;
        }

        public float getCenterY() {
            return 0.0f;
        }

        public android.graphics.Region getMagnificationRegion() {
            return null;
        }

        public android.graphics.Region getCurrentMagnificationRegion() {
            return null;
        }

        public boolean reset(boolean a0) {
            return false;
        }

        public boolean resetCurrentMagnification(boolean a0) {
            return false;
        }

        public boolean setMagnificationConfig(android.accessibilityservice.MagnificationConfig a0, boolean a1) {
            return false;
        }

        public boolean setScale(float a0, boolean a1) {
            return false;
        }

        public boolean setCenter(float a0, float a1, boolean a2) {
            return false;
        }

        public interface OnMagnificationChangedListener {

            default void onMagnificationChanged(android.accessibilityservice.AccessibilityService.MagnificationController a0, android.graphics.Region a1, float a2, float a3, float a4) {
            }

            default void onMagnificationChanged(android.accessibilityservice.AccessibilityService.MagnificationController a0, android.graphics.Region a1, android.accessibilityservice.MagnificationConfig a2) {
            }
        }
    }

    public final class ScreenshotResult {

        public ScreenshotResult() {
        }

        public android.graphics.ColorSpace getColorSpace() {
            return null;
        }

        public android.hardware.HardwareBuffer getHardwareBuffer() {
            return null;
        }

        public long getTimestamp() {
            return 0L;
        }
    }

    public final class SoftKeyboardController {

        public static final int ENABLE_IME_FAIL_BY_ADMIN = 1;
        public static final int ENABLE_IME_FAIL_UNKNOWN = 2;
        public static final int ENABLE_IME_SUCCESS = 0;

        public SoftKeyboardController() {
        }

        public void addOnShowModeChangedListener(android.accessibilityservice.AccessibilityService.SoftKeyboardController.OnShowModeChangedListener a0) {
        }

        public void addOnShowModeChangedListener(android.accessibilityservice.AccessibilityService.SoftKeyboardController.OnShowModeChangedListener a0, android.os.Handler a1) {
        }

        public boolean removeOnShowModeChangedListener(android.accessibilityservice.AccessibilityService.SoftKeyboardController.OnShowModeChangedListener a0) {
            return false;
        }

        public int getShowMode() {
            return 0;
        }

        public boolean setShowMode(int a0) {
            return false;
        }

        public boolean switchToInputMethod(java.lang.String a0) {
            return false;
        }

        public int setInputMethodEnabled(java.lang.String a0, boolean a1) {
            return 0;
        }

        public interface OnShowModeChangedListener {

            default void onShowModeChanged(android.accessibilityservice.AccessibilityService.SoftKeyboardController a0, int a1) {
            }
        }
    }

    public interface TakeScreenshotCallback {

        default void onSuccess(android.accessibilityservice.AccessibilityService.ScreenshotResult a0) {
        }

        default void onFailure(int a0) {
        }
    }
}
