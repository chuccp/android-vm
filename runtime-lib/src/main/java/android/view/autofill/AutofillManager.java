package android.view.autofill;

import android.graphics.Rect;
import android.view.View;

/**
 * Guest 侧 android.view.autofill.AutofillManager（AOSP 公开面补齐）。
 *
 * <p>VM 无系统 Autofill 服务：实例始终可获取（Compose/AndroidX 以 null 判定
 * 服务不可用并抛 IllegalStateException），功能面按「服务未启用」返回 false，
 * 回调登记/通知为空转。
 */
public class AutofillManager {

    private static final AutofillManager sInstance = new AutofillManager();

    public static AutofillManager getInstance() {
        return sInstance;
    }

    public static class AutofillCallback {
        public static final int EVENT_INPUT_SHOWN = 1;
        public static final int EVENT_INPUT_HIDDEN = 2;
        public static final int EVENT_INPUT_VIEW_ENTERED = 4;
        public static final int EVENT_INPUT_VIEW_EXITED = 8;

        public void onAutofillEvent(View view, int virtualId, int event) {
        }

        public void onAutofillEvent(View view, int virtualId) {
            onAutofillEvent(view, virtualId, EVENT_INPUT_HIDDEN);
        }
    }

    public boolean isEnabled() {
        return false;
    }

    public boolean isAutofillSupported() {
        return false;
    }

    public boolean hasEnabledAutofillServices() {
        return false;
    }

    public void registerCallback(AutofillCallback callback) {
    }

    public void unregisterCallback(AutofillCallback callback) {
    }

    public void notifyViewEntered(View view) {
    }

    public void notifyViewEntered(View view, int virtualId) {
    }

    public void notifyViewEntered(View view, int virtualId, Rect absBounds) {
    }

    public void notifyViewExited(View view) {
    }

    public void notifyViewExited(View view, int virtualId) {
    }

    public void notifyViewVisibilityChanged(View view, boolean isVisible) {
    }

    public void notifyViewVisibilityChanged(View view, int virtualId, boolean isVisible) {
    }

    public void notifyValueChanged(View view) {
    }

    public void notifyValueChanged(View view, int virtualId, AutofillValue value) {
    }

    public void requestAutofill(View view) {
    }

    public void requestAutofill(View view, int virtualId, Rect absBounds) {
    }

    public void cancelAutofillSession() {
    }

    public void commit() {
    }
}
