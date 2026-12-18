package android.text.method;

/**
 * Guest 侧 android.text.method.MetaKeyKeyListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MetaKeyKeyListener {

    public static final int META_ALT_LOCKED = 512;
    public static final int META_ALT_ON = 2;
    public static final int META_CAP_LOCKED = 256;
    public static final int META_SHIFT_ON = 1;
    public static final int META_SYM_LOCKED = 1024;
    public static final int META_SYM_ON = 4;

    public MetaKeyKeyListener() {
    }

    public static void resetMetaState(android.text.Spannable a0) {
    }

    public static int getMetaState(java.lang.CharSequence a0) {
        return 0;
    }

    public static int getMetaState(java.lang.CharSequence a0, android.view.KeyEvent a1) {
        return 0;
    }

    public static int getMetaState(java.lang.CharSequence a0, int a1) {
        return 0;
    }

    public static int getMetaState(java.lang.CharSequence a0, int a1, android.view.KeyEvent a2) {
        return 0;
    }

    public static void adjustMetaAfterKeypress(android.text.Spannable a0) {
    }

    public static boolean isMetaTracker(java.lang.CharSequence a0, java.lang.Object a1) {
        return false;
    }

    public static boolean isSelectingMetaTracker(java.lang.CharSequence a0, java.lang.Object a1) {
        return false;
    }

    public static void resetLockedMeta(android.text.Spannable a0) {
    }

    public boolean onKeyDown(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public boolean onKeyUp(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public void clearMetaKeyState(android.view.View a0, android.text.Editable a1, int a2) {
    }

    public static void clearMetaKeyState(android.text.Editable a0, int a1) {
    }

    public static long resetLockedMeta(long a0) {
        return 0L;
    }

    public static int getMetaState(long a0) {
        return 0;
    }

    public static int getMetaState(long a0, int a1) {
        return 0;
    }

    public static long adjustMetaAfterKeypress(long a0) {
        return 0L;
    }

    public static long handleKeyDown(long a0, int a1, android.view.KeyEvent a2) {
        return 0L;
    }

    public static long handleKeyUp(long a0, int a1, android.view.KeyEvent a2) {
        return 0L;
    }

    public long clearMetaKeyState(long a0, int a1) {
        return 0L;
    }
}
