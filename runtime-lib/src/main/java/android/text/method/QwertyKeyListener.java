package android.text.method;

/**
 * Guest 侧 android.text.method.QwertyKeyListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class QwertyKeyListener extends android.text.method.BaseKeyListener {

    public QwertyKeyListener(android.text.method.TextKeyListener.Capitalize a0, boolean a1) {
    }

    public static android.text.method.QwertyKeyListener getInstance(boolean a0, android.text.method.TextKeyListener.Capitalize a1) {
        return null;
    }

    public static android.text.method.QwertyKeyListener getInstanceForFullKeyboard() {
        return null;
    }

    public int getInputType() {
        return 0;
    }

    public boolean onKeyDown(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public static void markAsReplaced(android.text.Spannable a0, int a1, int a2, java.lang.String a3) {
    }
}
