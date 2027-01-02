package android.app;

import android.content.Context;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.TextView;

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

    // ---- VM 通用框架 ActionBar 状态与视图（主题/代码请求时才实例化）----
    private Window mWindow;
    private Activity mActivity;
    private Context mContext;
    private LinearLayout mBar;
    private TextView mTitleView;
    private TextView mHomeView;
    private int mHeightPx;
    private CharSequence mTitle = "";
    private CharSequence mSubtitle = "";
    private int mDisplayOptions = DISPLAY_SHOW_TITLE;
    private boolean mShowing = true;

    public ActionBar() {
    }

    /** Window.getActionBar() 首次创建时调用：按 Activity 当前 title/主题构建栏视图。 */
    public void attach(Window window) {
        mWindow = window;
        mContext = window.getContext();
        if (window.getCallback() instanceof Activity) {
            mActivity = (Activity) window.getCallback();
            if (mActivity.getTitle() == null
                    || mActivity.getTitle().length() == 0) {
                mActivity.ensureDefaultTitle();
            }
            mTitle = mActivity.getTitle();
            if (mTitle == null) mTitle = "";
        }
        float density = 1.0f;
        if (mContext != null && mContext.getResources() != null
                && mContext.getResources().getDisplayMetrics() != null) {
            density = mContext.getResources().getDisplayMetrics().density;
        }
        mHeightPx = (int) (56 * density + 0.5f);
        int barColor = android.content.VmContext.themeColorAttribute(
                mContext, 0x01010433);
        if (barColor == 0) barColor = 0xFF212121;
        if (mWindow != null) {
            // 框架默认 ActionBar 使用主题 colorPrimary：状态栏区域延续标题栏底色并使用浅色图标。
            if (mWindow.getStatusBarColor() == 0) {
                mWindow.setStatusBarColor(barColor);
            }
            android.view.VmHostWindowInsets.appearance(
                    0, android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
        }

        mBar = new LinearLayout(mContext);
        mBar.setOrientation(LinearLayout.HORIZONTAL);
        mBar.setBackgroundColor(barColor);
        mBar.setGravity(Gravity.CENTER_VERTICAL);
        mBar.setClickable(true);
        int padLeft = (int) (16 * density + 0.5f);
        int padRight = (int) (24 * density + 0.5f);
        mBar.setPadding(padLeft, 0, padRight, 0);

        mHomeView = new TextView(mContext);
        mHomeView.setText("\u2190");
        mHomeView.setTextColor(0xFFFFFFFF);
        mHomeView.setTextSize(27f);
        mHomeView.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        mHomeView.setGravity(Gravity.CENTER);
        mHomeView.setContentDescription("Navigate up");
        mHomeView.setClickable(true);
        mHomeView.setLayoutParams(new LinearLayout.LayoutParams(mHeightPx, mHeightPx));
        mHomeView.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                dispatchHome();
            }
        });
        mBar.addView(mHomeView);

        mTitleView = new TextView(mContext);
        mTitleView.setTextColor(0xFFFFFFFF);
        mTitleView.setTextSize(20f);
        mTitleView.setTypeface(android.graphics.Typeface.create("sans-serif-medium", 0));
        mTitleView.setSingleLine(true);
        mTitleView.setEllipsize(android.text.TextUtils$TruncateAt.END);
        mTitleView.setGravity(Gravity.CENTER_VERTICAL);
        mTitleView.setPadding(0, 0, 0, 0);
        mBar.addView(mTitleView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        syncViews();
    }

    public View getBarView() {
        return mBar;
    }

    public int getBarHeightPx() {
        return mHeightPx;
    }

    /** 为 ActionBar 背景区域预留系统状态栏高度（Android 15 edge-to-edge）。 */
    public void setStatusBarInset(int insetPx) {
        if (mBar == null) return;
        int top = insetPx > 0 ? insetPx : 0;
        mBar.setPadding(mBar.getPaddingLeft(), top, mBar.getPaddingRight(),
                mBar.getPaddingBottom());
    }

    private void syncViews() {
        if (mTitleView != null) mTitleView.setText(mTitle);
        updateHome();
    }

    private void updateHome() {
        if (mHomeView == null) return;
        boolean show = (mDisplayOptions & (DISPLAY_HOME_AS_UP | DISPLAY_SHOW_HOME)) != 0;
        mHomeView.setVisibility(show ? View.VISIBLE : View.GONE);
    }

    private void dispatchHome() {
        if (mWindow != null && mWindow.dispatchActionBarHome()) return;
        if (mActivity != null) mActivity.onBackPressed();
    }

    private void setTitleInternal(CharSequence title) {
        mTitle = title == null ? "" : title;
        if (mTitleView != null) mTitleView.setText(mTitle);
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
        setTitleInternal(a0);
    }

    public void setTitle(int a0) {
        if (mContext != null) setTitleInternal(mContext.getText(a0));
    }

    public void setSubtitle(java.lang.CharSequence a0) {
        mSubtitle = a0 == null ? "" : a0;
    }

    public void setSubtitle(int a0) {
    }

    public void setDisplayOptions(int a0) {
        mDisplayOptions = a0;
        updateHome();
    }

    public void setDisplayOptions(int a0, int a1) {
        mDisplayOptions = (mDisplayOptions & ~a1) | (a0 & a1);
        updateHome();
    }

    public void setDisplayUseLogoEnabled(boolean a0) {
        setDisplayOptions(a0 ? DISPLAY_USE_LOGO : 0, DISPLAY_USE_LOGO);
    }

    public void setDisplayShowHomeEnabled(boolean a0) {
        setDisplayOptions(a0 ? DISPLAY_SHOW_HOME : 0, DISPLAY_SHOW_HOME);
    }

    public void setDisplayHomeAsUpEnabled(boolean a0) {
        setDisplayOptions(a0 ? DISPLAY_HOME_AS_UP : 0, DISPLAY_HOME_AS_UP);
    }

    public void setDisplayShowTitleEnabled(boolean a0) {
        setDisplayOptions(a0 ? DISPLAY_SHOW_TITLE : 0, DISPLAY_SHOW_TITLE);
        if (mTitleView != null) mTitleView.setVisibility(a0 ? View.VISIBLE : View.GONE);
    }

    public void setDisplayShowCustomEnabled(boolean a0) {
        setDisplayOptions(a0 ? DISPLAY_SHOW_CUSTOM : 0, DISPLAY_SHOW_CUSTOM);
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
        return mTitle;
    }

    public java.lang.CharSequence getSubtitle() {
        return mSubtitle;
    }

    public int getNavigationMode() {
        return 0;
    }

    public void setNavigationMode(int a0) {
    }

    public int getDisplayOptions() {
        return mDisplayOptions;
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
        return mHeightPx;
    }

    public void show() {
        mShowing = true;
        if (mBar != null) mBar.setVisibility(View.VISIBLE);
    }

    public void hide() {
        mShowing = false;
        if (mBar != null) mBar.setVisibility(View.GONE);
    }

    public boolean isShowing() {
        return mShowing;
    }

    public void addOnMenuVisibilityListener(android.app.ActionBar.OnMenuVisibilityListener a0) {
    }

    public void removeOnMenuVisibilityListener(android.app.ActionBar.OnMenuVisibilityListener a0) {
    }

    public void setHomeButtonEnabled(boolean a0) {
    }

    public android.content.Context getThemedContext() {
        return mContext;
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
