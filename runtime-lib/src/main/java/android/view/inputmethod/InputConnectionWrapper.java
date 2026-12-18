package android.view.inputmethod;

/**
 * Guest 侧 android.view.inputmethod.InputConnectionWrapper（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class InputConnectionWrapper implements android.view.inputmethod.InputConnection {

    public InputConnectionWrapper() {
    }

    public InputConnectionWrapper(android.view.inputmethod.InputConnection a0, boolean a1) {
    }

    public void setTarget(android.view.inputmethod.InputConnection a0) {
    }

    public java.lang.CharSequence getTextBeforeCursor(int a0, int a1) {
        return null;
    }

    public java.lang.CharSequence getTextAfterCursor(int a0, int a1) {
        return null;
    }

    public java.lang.CharSequence getSelectedText(int a0) {
        return null;
    }

    public android.view.inputmethod.SurroundingText getSurroundingText(int a0, int a1, int a2) {
        return null;
    }

    public int getCursorCapsMode(int a0) {
        return 0;
    }

    public android.view.inputmethod.ExtractedText getExtractedText(android.view.inputmethod.ExtractedTextRequest a0, int a1) {
        return null;
    }

    public boolean deleteSurroundingTextInCodePoints(int a0, int a1) {
        return false;
    }

    public boolean deleteSurroundingText(int a0, int a1) {
        return false;
    }

    public boolean setComposingText(java.lang.CharSequence a0, int a1) {
        return false;
    }

    public boolean setComposingText(java.lang.CharSequence a0, int a1, android.view.inputmethod.TextAttribute a2) {
        return false;
    }

    public boolean setComposingRegion(int a0, int a1) {
        return false;
    }

    public boolean setComposingRegion(int a0, int a1, android.view.inputmethod.TextAttribute a2) {
        return false;
    }

    public boolean finishComposingText() {
        return false;
    }

    public boolean commitText(java.lang.CharSequence a0, int a1) {
        return false;
    }

    public boolean commitText(java.lang.CharSequence a0, int a1, android.view.inputmethod.TextAttribute a2) {
        return false;
    }

    public boolean commitCompletion(android.view.inputmethod.CompletionInfo a0) {
        return false;
    }

    public boolean commitCorrection(android.view.inputmethod.CorrectionInfo a0) {
        return false;
    }

    public boolean setSelection(int a0, int a1) {
        return false;
    }

    public boolean performEditorAction(int a0) {
        return false;
    }

    public boolean performContextMenuAction(int a0) {
        return false;
    }

    public boolean beginBatchEdit() {
        return false;
    }

    public boolean endBatchEdit() {
        return false;
    }

    public boolean sendKeyEvent(android.view.KeyEvent a0) {
        return false;
    }

    public boolean clearMetaKeyStates(int a0) {
        return false;
    }

    public boolean reportFullscreenMode(boolean a0) {
        return false;
    }

    public boolean performSpellCheck() {
        return false;
    }

    public boolean performPrivateCommand(java.lang.String a0, android.os.Bundle a1) {
        return false;
    }

    public void performHandwritingGesture(android.view.inputmethod.HandwritingGesture a0, java.util.concurrent.Executor a1, java.util.function.IntConsumer a2) {
    }

    public boolean previewHandwritingGesture(android.view.inputmethod.PreviewableHandwritingGesture a0, android.os.CancellationSignal a1) {
        return false;
    }

    public boolean requestCursorUpdates(int a0) {
        return false;
    }

    public boolean requestCursorUpdates(int a0, int a1) {
        return false;
    }

    public void requestTextBoundsInfo(android.graphics.RectF a0, java.util.concurrent.Executor a1, java.util.function.Consumer a2) {
    }

    public android.os.Handler getHandler() {
        return null;
    }

    public void closeConnection() {
    }

    public boolean commitContent(android.view.inputmethod.InputContentInfo a0, int a1, android.os.Bundle a2) {
        return false;
    }

    public boolean setImeConsumesInput(boolean a0) {
        return false;
    }

    public android.view.inputmethod.TextSnapshot takeSnapshot() {
        return null;
    }

    public boolean replaceText(int a0, int a1, java.lang.CharSequence a2, int a3, android.view.inputmethod.TextAttribute a4) {
        return false;
    }
}
