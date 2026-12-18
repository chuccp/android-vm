package android.hardware.input;

/**
 * Guest 侧 android.hardware.input.InputManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class InputManager {

    public static final java.lang.String ACTION_QUERY_KEYBOARD_LAYOUTS = "android.hardware.input.action.QUERY_KEYBOARD_LAYOUTS";
    public static final java.lang.String META_DATA_KEYBOARD_LAYOUTS = "android.hardware.input.metadata.KEYBOARD_LAYOUTS";

    public InputManager() {
    }

    public android.view.InputDevice getInputDevice(int a0) {
        return null;
    }

    public android.view.InputDevice.ViewBehavior getInputDeviceViewBehavior(int a0) {
        return null;
    }

    public int[] getInputDeviceIds() {
        return null;
    }

    public void registerInputDeviceListener(android.hardware.input.InputManager.InputDeviceListener a0, android.os.Handler a1) {
    }

    public void unregisterInputDeviceListener(android.hardware.input.InputManager.InputDeviceListener a0) {
    }

    public float getMaximumObscuringOpacityForTouch() {
        return 0.0f;
    }

    public android.view.VerifiedInputEvent verifyInputEvent(android.view.InputEvent a0) {
        return null;
    }

    public boolean isStylusPointerIconEnabled() {
        return false;
    }

    public android.hardware.input.HostUsiVersion getHostUsiVersion(android.view.Display a0) {
        return null;
    }

    public interface InputDeviceListener {

        default void onInputDeviceAdded(int a0) {
        }

        default void onInputDeviceRemoved(int a0) {
        }

        default void onInputDeviceChanged(int a0) {
        }
    }
}
