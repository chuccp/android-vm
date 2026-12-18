package android.text;

/**
 * Guest 侧 android.text.Selection（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Selection {

    public static final java.lang.Object SELECTION_END = null;
    public static final java.lang.Object SELECTION_START = null;

    public Selection() {
    }

    public static int getSelectionStart(java.lang.CharSequence a0) {
        return 0;
    }

    public static int getSelectionEnd(java.lang.CharSequence a0) {
        return 0;
    }

    public static void setSelection(android.text.Spannable a0, int a1, int a2) {
    }

    public static void setSelection(android.text.Spannable a0, int a1) {
    }

    public static void selectAll(android.text.Spannable a0) {
    }

    public static void extendSelection(android.text.Spannable a0, int a1) {
    }

    public static void removeSelection(android.text.Spannable a0) {
    }

    public static boolean moveUp(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveDown(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveLeft(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveRight(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveToParagraphStart(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveToParagraphEnd(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendToParagraphStart(android.text.Spannable a0) {
        return false;
    }

    public static boolean extendToParagraphEnd(android.text.Spannable a0) {
        return false;
    }

    public static boolean extendUp(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendDown(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendLeft(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendRight(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendToLeftEdge(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean extendToRightEdge(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveToLeftEdge(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }

    public static boolean moveToRightEdge(android.text.Spannable a0, android.text.Layout a1) {
        return false;
    }
}
