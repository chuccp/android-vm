package android.text.method;

/**
 * Guest 侧 android.text.method.BaseKeyListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BaseKeyListener extends android.text.method.MetaKeyKeyListener implements android.text.method.KeyListener {

    public BaseKeyListener() {
    }

    public boolean backspace(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public boolean forwardDelete(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public boolean onKeyDown(android.view.View a0, android.text.Editable a1, int a2, android.view.KeyEvent a3) {
        return false;
    }

    public boolean onKeyOther(android.view.View a0, android.text.Editable a1, android.view.KeyEvent a2) {
        return false;
    }
}
