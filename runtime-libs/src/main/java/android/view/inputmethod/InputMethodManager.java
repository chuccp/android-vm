package android.view.inputmethod;

import android.os.Bundle;
import android.os.IBinder;
import android.os.ResultReceiver;
import android.view.View;
import android.view.VmWindowInsets;

import java.util.Collections;
import java.util.List;

/**
 * Guest-side input method controller.
 *
 * <p>Host window injection is layered on top of this public contract; the
 * controller retains the latest show/hide request so callers observe coherent
 * local state even while no editor is attached.
 */
public final class InputMethodManager {
    public static final int SHOW_IMPLICIT = 0;
    public static final int SHOW_FORCED = 1;
    public static final int HIDE_IMPLICIT_ONLY = 0;
    public static final int HIDE_NOT_ALWAYS = 1;
    public static final int RESULT_UNCHANGED_SHOWN = 0;
    public static final int RESULT_UNCHANGED_HIDDEN = 1;
    public static final int RESULT_SHOWN = 2;
    public static final int RESULT_HIDDEN = 3;

    private View focusedView;
    private boolean shown;

    public InputMethodManager() {}

    public boolean showSoftInput(View view, int flags) {
        if (view == null) return false;
        focusedView = view;
        shown = true;
        VmWindowInsets.showIme();
        return true;
    }

    public boolean showSoftInput(View view, int flags, ResultReceiver resultReceiver) {
        boolean changed = showSoftInput(view, flags);
        if (resultReceiver != null) {
            resultReceiver.send(changed ? RESULT_SHOWN : RESULT_UNCHANGED_SHOWN, null);
        }
        return changed;
    }

    public boolean hideSoftInputFromWindow(IBinder windowToken, int flags) {
        if (!shown) return false;
        shown = false;
        VmWindowInsets.hideIme();
        return true;
    }

    public boolean hideSoftInputFromWindow(
            IBinder windowToken, int flags, ResultReceiver resultReceiver) {
        boolean changed = hideSoftInputFromWindow(windowToken, flags);
        if (resultReceiver != null) {
            resultReceiver.send(changed ? RESULT_HIDDEN : RESULT_UNCHANGED_HIDDEN, null);
        }
        return changed;
    }

    public void toggleSoftInput(int showFlags, int hideFlags) {
        shown = !shown;
        if (shown) VmWindowInsets.showIme(); else VmWindowInsets.hideIme();
    }

    public void toggleSoftInputFromWindow(IBinder windowToken, int showFlags, int hideFlags) {
        shown = !shown;
        if (shown) VmWindowInsets.showIme(); else VmWindowInsets.hideIme();
    }

    public void restartInput(View view) {
        focusedView = view;
    }

    public void viewClicked(View view) {
        focusedView = view;
    }

    public void updateSelection(
            View view, int selectionStart, int selectionEnd,
            int candidateStart, int candidateEnd) {
        focusedView = view;
    }

    public void sendAppPrivateCommand(View view, String action, Bundle data) {}

    public boolean isActive() {
        return focusedView != null;
    }

    public boolean isActive(View view) {
        return view != null && view == focusedView;
    }

    public boolean isAcceptingText() {
        return focusedView != null;
    }

    public boolean isFullscreenMode() {
        return false;
    }

    public List<InputMethodInfo> getInputMethodList() {
        return Collections.emptyList();
    }

    public List<InputMethodInfo> getEnabledInputMethodList() {
        return Collections.emptyList();
    }
}
