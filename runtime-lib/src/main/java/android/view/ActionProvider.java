package android.view;

/**
 * Guest 侧 android.view.ActionProvider（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ActionProvider {

    public ActionProvider() {
    }

    public ActionProvider(android.content.Context a0) {
    }

    public android.view.View onCreateActionView() {
        return null;
    }

    public android.view.View onCreateActionView(android.view.MenuItem a0) {
        return null;
    }

    public boolean overridesItemVisibility() {
        return false;
    }

    public boolean isVisible() {
        return false;
    }

    public void refreshVisibility() {
    }

    public boolean onPerformDefaultAction() {
        return false;
    }

    public boolean hasSubMenu() {
        return false;
    }

    public void onPrepareSubMenu(android.view.SubMenu a0) {
    }

    public void setVisibilityListener(android.view.ActionProvider.VisibilityListener a0) {
    }

    public interface VisibilityListener {

        default void onActionProviderVisibilityChanged(boolean a0) {
        }
    }
}
