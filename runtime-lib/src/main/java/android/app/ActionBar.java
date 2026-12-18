package android.app;

/**
 * Guest 侧 android.app.ActionBar（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ActionBar {

    public static final int DISPLAY_HOME_AS_UP = 4;
    public static final int DISPLAY_SHOW_CUSTOM = 16;
    public static final int DISPLAY_SHOW_HOME = 2;
    public static final int DISPLAY_SHOW_TITLE = 8;
    public static final int DISPLAY_USE_LOGO = 1;
    public static final int NAVIGATION_MODE_LIST = 1;
    public static final int NAVIGATION_MODE_STANDARD = 0;
    public static final int NAVIGATION_MODE_TABS = 2;

    public ActionBar() {
    }

    public void setCustomView(android.view.View a0) {
    }

    public void setCustomView(android.view.View a0, android.app.ActionBar.LayoutParams a1) {
    }

    public void setCustomView(int a0) {
    }

    public void setIcon(int a0) {
    }

    public void setIcon(android.graphics.drawable.Drawable a0) {
    }

    public void setLogo(int a0) {
    }

    public void setLogo(android.graphics.drawable.Drawable a0) {
    }

    public void setListNavigationCallbacks(android.widget.SpinnerAdapter a0, android.app.ActionBar.OnNavigationListener a1) {
    }

    public void setSelectedNavigationItem(int a0) {
    }

    public int getSelectedNavigationIndex() {
        return 0;
    }

    public int getNavigationItemCount() {
        return 0;
    }

    public void setTitle(java.lang.CharSequence a0) {
    }

    public void setTitle(int a0) {
    }

    public void setSubtitle(java.lang.CharSequence a0) {
    }

    public void setSubtitle(int a0) {
    }

    public void setDisplayOptions(int a0) {
    }

    public void setDisplayOptions(int a0, int a1) {
    }

    public void setDisplayUseLogoEnabled(boolean a0) {
    }

    public void setDisplayShowHomeEnabled(boolean a0) {
    }

    public void setDisplayHomeAsUpEnabled(boolean a0) {
    }

    public void setDisplayShowTitleEnabled(boolean a0) {
    }

    public void setDisplayShowCustomEnabled(boolean a0) {
    }

    public void setBackgroundDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setStackedBackgroundDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setSplitBackgroundDrawable(android.graphics.drawable.Drawable a0) {
    }

    public android.view.View getCustomView() {
        return null;
    }

    public java.lang.CharSequence getTitle() {
        return null;
    }

    public java.lang.CharSequence getSubtitle() {
        return null;
    }

    public int getNavigationMode() {
        return 0;
    }

    public void setNavigationMode(int a0) {
    }

    public int getDisplayOptions() {
        return 0;
    }

    public android.app.ActionBar.Tab newTab() {
        return null;
    }

    public void addTab(android.app.ActionBar.Tab a0) {
    }

    public void addTab(android.app.ActionBar.Tab a0, boolean a1) {
    }

    public void addTab(android.app.ActionBar.Tab a0, int a1) {
    }

    public void addTab(android.app.ActionBar.Tab a0, int a1, boolean a2) {
    }

    public void removeTab(android.app.ActionBar.Tab a0) {
    }

    public void removeTabAt(int a0) {
    }

    public void removeAllTabs() {
    }

    public void selectTab(android.app.ActionBar.Tab a0) {
    }

    public android.app.ActionBar.Tab getSelectedTab() {
        return null;
    }

    public android.app.ActionBar.Tab getTabAt(int a0) {
        return null;
    }

    public int getTabCount() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public void show() {
    }

    public void hide() {
    }

    public boolean isShowing() {
        return false;
    }

    public void addOnMenuVisibilityListener(android.app.ActionBar.OnMenuVisibilityListener a0) {
    }

    public void removeOnMenuVisibilityListener(android.app.ActionBar.OnMenuVisibilityListener a0) {
    }

    public void setHomeButtonEnabled(boolean a0) {
    }

    public android.content.Context getThemedContext() {
        return null;
    }

    public void setHomeAsUpIndicator(android.graphics.drawable.Drawable a0) {
    }

    public void setHomeAsUpIndicator(int a0) {
    }

    public void setHomeActionContentDescription(java.lang.CharSequence a0) {
    }

    public void setHomeActionContentDescription(int a0) {
    }

    public void setHideOnContentScrollEnabled(boolean a0) {
    }

    public boolean isHideOnContentScrollEnabled() {
        return false;
    }

    public int getHideOffset() {
        return 0;
    }

    public void setHideOffset(int a0) {
    }

    public void setElevation(float a0) {
    }

    public float getElevation() {
        return 0.0f;
    }

    public class LayoutParams extends android.view.ViewGroup.MarginLayoutParams {

        public int gravity = 0;

        public LayoutParams() {
        }

        public LayoutParams(android.content.Context a0, android.util.AttributeSet a1) {
        }

        public LayoutParams(int a0, int a1) {
        }

        public LayoutParams(int a0, int a1, int a2) {
        }

        public LayoutParams(int a0) {
        }

        public LayoutParams(android.app.ActionBar.LayoutParams a0) {
        }

        public LayoutParams(android.view.ViewGroup.LayoutParams a0) {
        }
    }

    public interface OnMenuVisibilityListener {

        default void onMenuVisibilityChanged(boolean a0) {
        }
    }

    public interface OnNavigationListener {

        default boolean onNavigationItemSelected(int a0, long a1) {
            return false;
        }
    }

    public class Tab {

        public static final int INVALID_POSITION = -1;

        public Tab() {
        }

        public int getPosition() {
            return 0;
        }

        public android.graphics.drawable.Drawable getIcon() {
            return null;
        }

        public java.lang.CharSequence getText() {
            return null;
        }

        public android.app.ActionBar.Tab setIcon(android.graphics.drawable.Drawable a0) {
            return null;
        }

        public android.app.ActionBar.Tab setIcon(int a0) {
            return null;
        }

        public android.app.ActionBar.Tab setText(java.lang.CharSequence a0) {
            return null;
        }

        public android.app.ActionBar.Tab setText(int a0) {
            return null;
        }

        public android.app.ActionBar.Tab setCustomView(android.view.View a0) {
            return null;
        }

        public android.app.ActionBar.Tab setCustomView(int a0) {
            return null;
        }

        public android.view.View getCustomView() {
            return null;
        }

        public android.app.ActionBar.Tab setTag(java.lang.Object a0) {
            return null;
        }

        public java.lang.Object getTag() {
            return null;
        }

        public android.app.ActionBar.Tab setTabListener(android.app.ActionBar.TabListener a0) {
            return null;
        }

        public void select() {
        }

        public android.app.ActionBar.Tab setContentDescription(int a0) {
            return null;
        }

        public android.app.ActionBar.Tab setContentDescription(java.lang.CharSequence a0) {
            return null;
        }

        public java.lang.CharSequence getContentDescription() {
            return null;
        }
    }

    public interface TabListener {

        default void onTabSelected(android.app.ActionBar.Tab a0, android.app.FragmentTransaction a1) {
        }

        default void onTabUnselected(android.app.ActionBar.Tab a0, android.app.FragmentTransaction a1) {
        }

        default void onTabReselected(android.app.ActionBar.Tab a0, android.app.FragmentTransaction a1) {
        }
    }
}
