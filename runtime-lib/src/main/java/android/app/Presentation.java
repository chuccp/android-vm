package android.app;

/**
 * Guest 侧 android.app.Presentation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Presentation extends android.app.Dialog {

    public Presentation() {
        super((android.content.Context) null);
    }

    public Presentation(android.content.Context a0, android.view.Display a1) {
        super(a0);
    }

    public Presentation(android.content.Context a0, android.view.Display a1, int a2) {
        super(a0);
    }

    public android.view.Display getDisplay() {
        return null;
    }

    public android.content.res.Resources getResources() {
        return null;
    }

    public void onStart() {
    }

    public void onStop() {
    }

    public void show() {
    }

    public void onDisplayRemoved() {
    }

    public void onDisplayChanged() {
    }
}
