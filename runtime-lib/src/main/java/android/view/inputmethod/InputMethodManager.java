package android.view.inputmethod;

import android.os.IBinder;
import android.view.View;
import android.view.VmHostWindowInsets;

/** Guest IME manager delegating visibility changes to the host UI bridge. */
public class InputMethodManager {
    public static final int SHOW_IMPLICIT = 1;
    public static final int SHOW_FORCED = 2;
    public static final int HIDE_IMPLICIT_ONLY = 1;
    public static final int HIDE_NOT_ALWAYS = 2;
    public static final int RESULT_UNCHANGED_SHOWN = 0;
    public static final int RESULT_UNCHANGED_HIDDEN = 1;
    public static final int RESULT_SHOWN = 2;
    public static final int RESULT_HIDDEN = 3;

    private static final InputMethodManager INSTANCE = new InputMethodManager();

    private InputMethodManager() {
    }

    public static InputMethodManager getInstance() {
        return INSTANCE;
    }

    public boolean showSoftInput(View view, int flags) {
        return VmHostWindowInsets.showIme();
    }

    public boolean showSoftInput(View view, int flags,
                                 ResultReceiver resultReceiver) {
        boolean shown = showSoftInput(view, flags);
        if (resultReceiver != null) {
            resultReceiver.onResult(shown ? RESULT_SHOWN : RESULT_UNCHANGED_SHOWN, null);
        }
        return shown;
    }

    public boolean hideSoftInputFromWindow(IBinder windowToken, int flags) {
        return VmHostWindowInsets.hideIme();
    }

    public boolean hideSoftInputFromWindow(IBinder windowToken, int flags,
                                           ResultReceiver resultReceiver) {
        boolean hidden = hideSoftInputFromWindow(windowToken, flags);
        if (resultReceiver != null) {
            resultReceiver.onResult(hidden ? RESULT_HIDDEN : RESULT_UNCHANGED_HIDDEN, null);
        }
        return hidden;
    }

    public void toggleSoftInput(int showFlags, int hideFlags) {
        // Toggling is driven by the host IME state; keep a deterministic local no-op.
    }

    public void toggleSoftInputFromWindow(IBinder windowToken, int showFlags,
                                          int hideFlags) {
    }

    public boolean isActive() {
        return false;
    }

    public boolean isActive(View view) {
        return false;
    }

    public boolean isWatchingCursor(View view) {
        return false;
    }

    /** AOSP InputMethodManager.getInputMethodList（VM 无系统 IME 服务，返回空列表）。 */
    public java.util.List<InputMethodInfo> getInputMethodList() {
        return new java.util.ArrayList<InputMethodInfo>();
    }

    public java.util.List<InputMethodInfo> getEnabledInputMethodList() {
        return new java.util.ArrayList<InputMethodInfo>();
    }

    public boolean isAcceptingText() {
        return false;
    }

    public void restartInput(View view) {
    }

    public void showSoftInput() {
        VmHostWindowInsets.showIme();
    }

    public void hideSoftInput() {
        VmHostWindowInsets.hideIme();
    }

    public void updateSelection(View view, int selectionStart, int selectionEnd,
                                int candidatesStart, int candidatesEnd) {
    }

    /** Minimal result callback used by the compat IME API. */
    public interface ResultReceiver {
        int RESULT_SHOWN = 2;
        int RESULT_HIDDEN = 3;
        int RESULT_UNCHANGED_SHOWN = 0;
        int RESULT_UNCHANGED_HIDDEN = 1;

        void onResult(int resultCode, android.os.Bundle data);
    }
}
