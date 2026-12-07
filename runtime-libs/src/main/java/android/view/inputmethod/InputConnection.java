package android.view.inputmethod;

import android.os.Handler;
import android.view.KeyEvent;

/** Guest-side IME editing contract. */
public interface InputConnection {
    int GET_TEXT_WITH_STYLES = 0x00000001;
    int GET_EXTRACTED_TEXT_MONITOR = 0x00000001;

    boolean beginBatchEdit();

    boolean endBatchEdit();

    boolean commitText(CharSequence text, int newCursorPosition);

    boolean setComposingText(CharSequence text, int newCursorPosition);

    boolean setComposingRegion(int start, int end);

    boolean finishComposingText();

    boolean setSelection(int start, int end);

    boolean performEditorAction(int editorAction);

    boolean sendKeyEvent(KeyEvent event);

    boolean deleteSurroundingText(int beforeLength, int afterLength);

    CharSequence getTextBeforeCursor(int length, int flags);

    CharSequence getTextAfterCursor(int length, int flags);

    boolean clearMetaKeyStates(int states);

    boolean reportFullscreenMode(boolean enabled);

    boolean performPrivateCommand(String action, android.os.Bundle data);

    Handler getHandler();

    void closeConnection();
}
