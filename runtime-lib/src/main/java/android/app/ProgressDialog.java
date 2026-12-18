package android.app;

/**
 * Guest 侧 android.app.ProgressDialog（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ProgressDialog extends android.app.AlertDialog {

    public static final int STYLE_HORIZONTAL = 1;
    public static final int STYLE_SPINNER = 0;

    public ProgressDialog() {
        super((android.content.Context) null);
    }

    public ProgressDialog(android.content.Context a0) {
        super(a0);
    }

    public ProgressDialog(android.content.Context a0, int a1) {
        super(a0);
    }

    public static android.app.ProgressDialog show(android.content.Context a0, java.lang.CharSequence a1, java.lang.CharSequence a2) {
        return null;
    }

    public static android.app.ProgressDialog show(android.content.Context a0, java.lang.CharSequence a1, java.lang.CharSequence a2, boolean a3) {
        return null;
    }

    public static android.app.ProgressDialog show(android.content.Context a0, java.lang.CharSequence a1, java.lang.CharSequence a2, boolean a3, boolean a4) {
        return null;
    }

    public static android.app.ProgressDialog show(android.content.Context a0, java.lang.CharSequence a1, java.lang.CharSequence a2, boolean a3, boolean a4, android.content.DialogInterface.OnCancelListener a5) {
        return null;
    }

    public void onCreate(android.os.Bundle a0) {
    }

    public void onStart() {
    }

    public void onStop() {
    }

    public void setProgress(int a0) {
    }

    public void setSecondaryProgress(int a0) {
    }

    public int getProgress() {
        return 0;
    }

    public int getSecondaryProgress() {
        return 0;
    }

    public int getMax() {
        return 0;
    }

    public void setMax(int a0) {
    }

    public void incrementProgressBy(int a0) {
    }

    public void incrementSecondaryProgressBy(int a0) {
    }

    public void setProgressDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setIndeterminateDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setIndeterminate(boolean a0) {
    }

    public boolean isIndeterminate() {
        return false;
    }

    public void setMessage(java.lang.CharSequence a0) {
    }

    public void setProgressStyle(int a0) {
    }

    public void setProgressNumberFormat(java.lang.String a0) {
    }

    public void setProgressPercentFormat(java.text.NumberFormat a0) {
    }
}
