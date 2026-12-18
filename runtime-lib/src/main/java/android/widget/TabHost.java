package android.widget;

/**
 * Guest 侧 android.widget.TabHost（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TabHost extends android.widget.FrameLayout implements android.view.ViewTreeObserver.OnTouchModeChangeListener {

    public TabHost(android.content.Context a0) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public TabHost(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public android.widget.TabHost.TabSpec newTabSpec(java.lang.String a0) {
        return null;
    }

    public void setup() {
    }

    public void setup(android.app.LocalActivityManager a0) {
    }

    public void onTouchModeChanged(boolean a0) {
    }

    public void addTab(android.widget.TabHost.TabSpec a0) {
    }

    public void clearAllTabs() {
    }

    public android.widget.TabWidget getTabWidget() {
        return null;
    }

    public int getCurrentTab() {
        return 0;
    }

    public java.lang.String getCurrentTabTag() {
        return null;
    }

    public android.view.View getCurrentTabView() {
        return null;
    }

    public android.view.View getCurrentView() {
        return null;
    }

    public void setCurrentTabByTag(java.lang.String a0) {
    }

    public android.widget.FrameLayout getTabContentView() {
        return null;
    }

    public boolean dispatchKeyEvent(android.view.KeyEvent a0) {
        return false;
    }

    public void dispatchWindowFocusChanged(boolean a0) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void setCurrentTab(int a0) {
    }

    public void setOnTabChangedListener(android.widget.TabHost.OnTabChangeListener a0) {
    }

    public interface OnTabChangeListener {

        default void onTabChanged(java.lang.String a0) {
        }
    }

    public interface TabContentFactory {

        default android.view.View createTabContent(java.lang.String a0) {
            return null;
        }
    }

    public class TabSpec {

        public TabSpec(android.widget.TabHost a0) {
        }

        public android.widget.TabHost.TabSpec setIndicator(java.lang.CharSequence a0) {
            return null;
        }

        public android.widget.TabHost.TabSpec setIndicator(java.lang.CharSequence a0, android.graphics.drawable.Drawable a1) {
            return null;
        }

        public android.widget.TabHost.TabSpec setIndicator(android.view.View a0) {
            return null;
        }

        public android.widget.TabHost.TabSpec setContent(int a0) {
            return null;
        }

        public android.widget.TabHost.TabSpec setContent(android.widget.TabHost.TabContentFactory a0) {
            return null;
        }

        public android.widget.TabHost.TabSpec setContent(android.content.Intent a0) {
            return null;
        }

        public java.lang.String getTag() {
            return null;
        }
    }
}
