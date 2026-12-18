package android.view;

/**
 * Guest 侧 android.view.ActionMode（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ActionMode {

    public static final int DEFAULT_HIDE_DURATION = -1;
    public static final int TYPE_FLOATING = 1;
    public static final int TYPE_PRIMARY = 0;

    public ActionMode() {
    }

    public void setTag(java.lang.Object a0) {
    }

    public java.lang.Object getTag() {
        return null;
    }

    public void setTitle(java.lang.CharSequence a0) {
    }

    public void setTitle(int a0) {
    }

    public void setSubtitle(java.lang.CharSequence a0) {
    }

    public void setSubtitle(int a0) {
    }

    public void setTitleOptionalHint(boolean a0) {
    }

    public boolean getTitleOptionalHint() {
        return false;
    }

    public boolean isTitleOptional() {
        return false;
    }

    public void setCustomView(android.view.View a0) {
    }

    public void setType(int a0) {
    }

    public int getType() {
        return 0;
    }

    public void invalidate() {
    }

    public void invalidateContentRect() {
    }

    public void hide(long a0) {
    }

    public void finish() {
    }

    public android.view.Menu getMenu() {
        return null;
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public java.lang.CharSequence getSubtitle() {
        return null;
    }

    public android.view.View getCustomView() {
        return null;
    }

    public android.view.MenuInflater getMenuInflater() {
        return null;
    }

    public void onWindowFocusChanged(boolean a0) {
    }

    public interface Callback {

        default boolean onCreateActionMode(android.view.ActionMode a0, android.view.Menu a1) {
            return false;
        }

        default boolean onPrepareActionMode(android.view.ActionMode a0, android.view.Menu a1) {
            return false;
        }

        default boolean onActionItemClicked(android.view.ActionMode a0, android.view.MenuItem a1) {
            return false;
        }

        default void onDestroyActionMode(android.view.ActionMode a0) {
        }
    }

    public class Callback2 implements android.view.ActionMode.Callback {

        public Callback2() {
        }

        public void onGetContentRect(android.view.ActionMode a0, android.view.View a1, android.graphics.Rect a2) {
        }
    }
}
