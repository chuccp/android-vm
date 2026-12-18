package android.text.method;

/**
 * Guest 侧 android.text.method.NumberKeyListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class NumberKeyListener extends android.text.method.BaseKeyListener implements android.text.InputFilter {

    public NumberKeyListener() {
    }

    public char[] getAcceptedChars() {
        return null;
    }

    public int lookup(android.view.KeyEvent a0, android.text.Spannable a1) {
        return 0;
    }

    public java.lang.CharSequence filter(java.lang.CharSequence a0, int a1, int a2, android.text.Spanned a3, int a4, int a5) {
        return null;
    }

    public static boolean ok(char[] a0, char a1) {
        return false;
    }

    public boolean onKeyDown(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }
}
