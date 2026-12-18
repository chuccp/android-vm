package android.view.accessibility;

/**
 * Guest 侧 android.view.accessibility.AccessibilityNodeProvider（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AccessibilityNodeProvider {

    public static final int HOST_VIEW_ID = -1;

    public AccessibilityNodeProvider() {
    }

    public android.view.accessibility.AccessibilityNodeInfo createAccessibilityNodeInfo(int a0) {
        return null;
    }

    public void addExtraDataToAccessibilityNodeInfo(int a0, android.view.accessibility.AccessibilityNodeInfo a1, java.lang.String a2, android.os.Bundle a3) {
    }

    public boolean performAction(int a0, int a1, android.os.Bundle a2) {
        return false;
    }

    public java.util.List findAccessibilityNodeInfosByText(java.lang.String a0, int a1) {
        return null;
    }

    public android.view.accessibility.AccessibilityNodeInfo findFocus(int a0) {
        return null;
    }
}
