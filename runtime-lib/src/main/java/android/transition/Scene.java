package android.transition;

/**
 * Guest 侧 android.transition.Scene（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Scene {

    public Scene() {
    }

    public Scene(android.view.ViewGroup a0) {
    }

    public Scene(android.view.ViewGroup a0, android.view.View a1) {
    }

    public Scene(android.view.ViewGroup a0, android.view.ViewGroup a1) {
    }

    public static android.transition.Scene getSceneForLayout(android.view.ViewGroup a0, int a1, android.content.Context a2) {
        return null;
    }

    public android.view.ViewGroup getSceneRoot() {
        return null;
    }

    public void exit() {
    }

    public void enter() {
    }

    public static android.transition.Scene getCurrentScene(android.view.ViewGroup a0) {
        return null;
    }

    public void setEnterAction(java.lang.Runnable a0) {
    }

    public void setExitAction(java.lang.Runnable a0) {
    }
}
