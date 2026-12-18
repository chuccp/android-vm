package android.app;

/**
 * Guest 侧 android.app.KeyguardManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class KeyguardManager {

    public KeyguardManager() {
    }

    public android.content.Intent createConfirmDeviceCredentialIntent(java.lang.CharSequence a0, java.lang.CharSequence a1) {
        return null;
    }

    public android.app.KeyguardManager.KeyguardLock newKeyguardLock(java.lang.String a0) {
        return null;
    }

    public boolean isKeyguardLocked() {
        return false;
    }

    public boolean isKeyguardSecure() {
        return false;
    }

    public boolean inKeyguardRestrictedInputMode() {
        return false;
    }

    public boolean isDeviceLocked() {
        return false;
    }

    public boolean isDeviceSecure() {
        return false;
    }

    public void requestDismissKeyguard(android.app.Activity a0, android.app.KeyguardManager.KeyguardDismissCallback a1) {
    }

    public void exitKeyguardSecurely(android.app.KeyguardManager.OnKeyguardExitResult a0) {
    }

    public void addKeyguardLockedStateListener(java.util.concurrent.Executor a0, android.app.KeyguardManager.KeyguardLockedStateListener a1) {
    }

    public void removeKeyguardLockedStateListener(android.app.KeyguardManager.KeyguardLockedStateListener a0) {
    }

    public class KeyguardDismissCallback {

        public KeyguardDismissCallback() {
        }

        public void onDismissError() {
        }

        public void onDismissSucceeded() {
        }

        public void onDismissCancelled() {
        }
    }

    public class KeyguardLock {

        public KeyguardLock() {
        }

        public KeyguardLock(android.app.KeyguardManager a0) {
        }

        public void disableKeyguard() {
        }

        public void reenableKeyguard() {
        }
    }

    public interface KeyguardLockedStateListener {

        default void onKeyguardLockedStateChanged(boolean a0) {
        }
    }

    public interface OnKeyguardExitResult {

        default void onKeyguardExitResult(boolean a0) {
        }
    }
}
