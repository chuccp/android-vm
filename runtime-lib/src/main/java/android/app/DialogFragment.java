package android.app;

/**
 * Guest 侧 android.app.DialogFragment（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DialogFragment extends android.app.Fragment implements android.content.DialogInterface.OnCancelListener {

    public static final int STYLE_NORMAL = 0;
    public static final int STYLE_NO_FRAME = 2;
    public static final int STYLE_NO_INPUT = 3;
    public static final int STYLE_NO_TITLE = 1;

    public DialogFragment() {
    }

    public void setStyle(int a0, int a1) {
    }

    public void show(android.app.FragmentManager a0, java.lang.String a1) {
    }

    public int show(android.app.FragmentTransaction a0, java.lang.String a1) {
        return 0;
    }

    public void dismiss() {
    }

    public void dismissAllowingStateLoss() {
    }

    public android.app.Dialog getDialog() {
        return null;
    }

    public int getTheme() {
        return 0;
    }

    public void setCancelable(boolean a0) {
    }

    public boolean isCancelable() {
        return false;
    }

    public void setShowsDialog(boolean a0) {
    }

    public boolean getShowsDialog() {
        return false;
    }

    public void onAttach(android.content.Context a0) {
    }

    public void onDetach() {
    }

    public void onCreate(android.os.Bundle a0) {
    }

    public android.view.LayoutInflater onGetLayoutInflater(android.os.Bundle a0) {
        return null;
    }

    public android.app.Dialog onCreateDialog(android.os.Bundle a0) {
        return null;
    }

    public void onCancel(android.content.DialogInterface a0) {
    }

    public void onDismiss(android.content.DialogInterface a0) {
    }

    public void onActivityCreated(android.os.Bundle a0) {
    }

    public void onStart() {
    }

    public void onSaveInstanceState(android.os.Bundle a0) {
    }

    public void onStop() {
    }

    public void onDestroyView() {
    }

    public void dump(java.lang.String a0, java.io.FileDescriptor a1, java.io.PrintWriter a2, java.lang.String[] a3) {
    }
}
