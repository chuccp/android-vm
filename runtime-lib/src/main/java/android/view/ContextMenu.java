package android.view;

/**
 * Guest 侧 android.view.ContextMenu（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface ContextMenu extends android.view.Menu {

    default android.view.ContextMenu setHeaderTitle(int a0) {
        return null;
    }

    default android.view.ContextMenu setHeaderTitle(java.lang.CharSequence a0) {
        return null;
    }

    default android.view.ContextMenu setHeaderIcon(int a0) {
        return null;
    }

    default android.view.ContextMenu setHeaderIcon(android.graphics.drawable.Drawable a0) {
        return null;
    }

    default android.view.ContextMenu setHeaderView(android.view.View a0) {
        return null;
    }

    default void clearHeader() {
    }

    public interface ContextMenuInfo {

    }
}
