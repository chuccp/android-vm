package android.view;

/**
 * Guest 侧 android.view.SubMenu（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface SubMenu extends android.view.Menu {

    default android.view.SubMenu setHeaderTitle(int a0) {
        return null;
    }

    default android.view.SubMenu setHeaderTitle(java.lang.CharSequence a0) {
        return null;
    }

    default android.view.SubMenu setHeaderIcon(int a0) {
        return null;
    }

    default android.view.SubMenu setHeaderIcon(android.graphics.drawable.Drawable a0) {
        return null;
    }

    default android.view.SubMenu setHeaderView(android.view.View a0) {
        return null;
    }

    default void clearHeader() {
    }

    default android.view.SubMenu setIcon(int a0) {
        return null;
    }

    default android.view.SubMenu setIcon(android.graphics.drawable.Drawable a0) {
        return null;
    }

    default android.view.MenuItem getItem() {
        return null;
    }
}
