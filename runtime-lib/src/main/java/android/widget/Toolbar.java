package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.Toolbar（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class Toolbar extends FrameLayout {

    /** 场景导出读取的标题排版/字号/颜色字段（对齐平台 Toolbar 默认标题样式）。 */
    private int mGravity;
    private float mTextSize;
    private int mTextColor;

    public Toolbar(Context context) {
        super(context);
        initToolbar(context);
    }

    public Toolbar(Context context, AttributeSet attrs) {
        super(context, attrs);
        initToolbar(context);
    }

    public Toolbar(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        initToolbar(context);
    }

    public Toolbar(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        initToolbar(context);
    }

    private void initToolbar(Context context) {
        float density = 1.0f;
        if (context != null && context.getResources() != null
                && context.getResources().getDisplayMetrics() != null) {
            density = context.getResources().getDisplayMetrics().density;
        }
        int inset = (int) (16f * density + 0.5f);
        if (getPaddingLeft() == 0 && getPaddingRight() == 0) {
            setPadding(inset, getPaddingTop(), inset, getPaddingBottom());
        }
        mGravity = android.view.Gravity.START | android.view.Gravity.CENTER_VERTICAL;
        mTextSize = 20f * density;
        int color = android.content.VmContext.themeColorAttribute(context, 0x01010036);
        mTextColor = color != 0 ? color : 0xFF212121;
    }

    /** AOSP 同形：菜单项点击回调（合成 lambda 会实现它）。 */
    public interface OnMenuItemClickListener {
        boolean onMenuItemClick(android.view.MenuItem item);
    }

    private CharSequence mTitle;
    private CharSequence mSubtitle;
    private OnMenuItemClickListener mOnMenuItemClickListener;

    public void setOnMenuItemClickListener(OnMenuItemClickListener listener) {
        mOnMenuItemClickListener = listener;
    }

    /** AOSP 同形：本 Toolbar 的菜单（直跑线会直接 getMenu 后 add 项）。 */
    public android.view.Menu getMenu() {
        if (mMenu == null) mMenu = new ToolbarMenu();
        return mMenu;
    }

    /** 最小菜单实现：只维护项集合状态。 */
    private final class ToolbarMenu implements android.view.Menu {
        private final java.util.ArrayList<android.view.MenuItem> mItems =
                new java.util.ArrayList<>();
        /**
         * 菜单项标题镜像（String[]）。
         *
         * <p>场景导出按 mMenu.mTitleArray 读标题串（JoinStringArray 逐元素取
         * VString）。此前本类只有 mItems，这个字段不存在，kPropMenuItems 永远
         * 为空，宿主因此既不显示溢出菜单（⋮），也拿不到菜单项。
         */
        private String[] mTitleArray = new String[0];

        /** 菜单项变更后重建标题镜像（add/remove 都会调用）。 */
        private void syncTitleArray() {
            String[] titles = new String[mItems.size()];
            for (int i = 0; i < mItems.size(); i++) {
                CharSequence title = mItems.get(i).getTitle();
                titles[i] = title == null ? "" : title.toString();
            }
            mTitleArray = titles;
        }

        @Override
        public android.view.MenuItem add(CharSequence title) {
            return add(NONE, 0, mItems.size(), title);
        }

        @Override
        public android.view.MenuItem add(int groupId, int itemId, int order, CharSequence title) {
            ToolbarMenuItem item = new ToolbarMenuItem(itemId, order, title);
            mItems.add(item);
            syncTitleArray();
            return item;
        }

        @Override
        public android.view.MenuItem findItem(int id) {
            for (int i = 0; i < mItems.size(); i++) {
                if (mItems.get(i).getItemId() == id) return mItems.get(i);
            }
            return null;
        }

        @Override
        public int size() {
            return mItems.size();
        }

        @Override
        public android.view.MenuItem getItem(int index) {
            return index >= 0 && index < mItems.size() ? mItems.get(index) : null;
        }

        @Override
        public void removeItem(int id) {
            for (int i = 0; i < mItems.size(); i++) {
                if (mItems.get(i).getItemId() == id) {
                    mItems.remove(i);
                    return;
                }
            }
        }

        @Override
        public void clear() {
            mItems.clear();
        }

        @Override
        public boolean hasVisibleItems() {
            for (int i = 0; i < mItems.size(); i++) {
                if (mItems.get(i).isVisible()) return true;
            }
            return false;
        }
    }

    /** 最小菜单项实现：保存标题/可见/可用/勾选状态。 */
    private static final class ToolbarMenuItem implements android.view.MenuItem {
        private final int mItemId;
        private final int mOrder;
        private CharSequence mTitle;
        private CharSequence mSubtitle;
        private android.graphics.drawable.Drawable mIcon;
        private boolean mVisible = true;
        private boolean mEnabled = true;
        private boolean mCheckable;
        private boolean mChecked;

        ToolbarMenuItem(int itemId, int order, CharSequence title) {
            mItemId = itemId;
            mOrder = order;
            mTitle = title;
        }

        @Override
        public int getItemId() {
            return mItemId;
        }

        @Override
        public int getGroupId() {
            return android.view.Menu.NONE;
        }

        @Override
        public int getOrder() {
            return mOrder;
        }

        @Override
        public android.view.MenuItem setTitle(CharSequence title) {
            mTitle = title;
            return this;
        }

        @Override
        public android.view.MenuItem setTitle(int title) {
            return this;
        }

        @Override
        public CharSequence getTitle() {
            return mTitle;
        }

        @Override
        public android.view.MenuItem setIcon(android.graphics.drawable.Drawable icon) {
            mIcon = icon;
            return this;
        }

        @Override
        public android.view.MenuItem setIcon(int iconRes) {
            return this;
        }

        @Override
        public android.graphics.drawable.Drawable getIcon() {
            return mIcon;
        }

        @Override
        public android.view.MenuItem setVisible(boolean visible) {
            mVisible = visible;
            return this;
        }

        @Override
        public boolean isVisible() {
            return mVisible;
        }

        @Override
        public android.view.MenuItem setEnabled(boolean enabled) {
            mEnabled = enabled;
            return this;
        }

        @Override
        public boolean isEnabled() {
            return mEnabled;
        }

        @Override
        public android.view.MenuItem setCheckable(boolean checkable) {
            mCheckable = checkable;
            return this;
        }

        @Override
        public boolean isCheckable() {
            return mCheckable;
        }

        @Override
        public android.view.MenuItem setChecked(boolean checked) {
            mChecked = checked;
            return this;
        }

        @Override
        public boolean isChecked() {
            return mChecked;
        }


        @Override
        public android.view.MenuItem setTitleCondensed(CharSequence title) {
            return this;
        }

        @Override
        public CharSequence getTitleCondensed() {
            return mTitle;
        }

        @Override
        public android.view.MenuItem setIntent(android.content.Intent intent) {
            return this;
        }

        @Override
        public android.content.Intent getIntent() {
            return null;
        }

        @Override
        public android.view.MenuItem setShortcut(char numericChar, char alphaChar) {
            return this;
        }

        @Override
        public android.view.MenuItem setNumericShortcut(char numericChar) {
            return this;
        }

        @Override
        public char getNumericShortcut() {
            return 0;
        }

        @Override
        public android.view.MenuItem setAlphabeticShortcut(char alphaChar) {
            return this;
        }

        @Override
        public char getAlphabeticShortcut() {
            return 0;
        }

        @Override
        public boolean hasSubMenu() {
            return false;
        }

        @Override
        public android.view.MenuItem setOnMenuItemClickListener(OnMenuItemClickListener menuItemClickListener) {
            return this;
        }

        @Override
        public android.view.View getActionView() {
            return null;
        }

        @Override
        public android.view.MenuItem setActionView(android.view.View view) {
            return this;
        }

        @Override
        public android.view.MenuItem setActionView(int resId) {
            return this;
        }

        @Override
        public boolean expandActionView() {
            return false;
        }

        @Override
        public boolean isActionViewExpanded() {
            return false;
        }

        @Override
        public android.view.MenuItem setOnActionExpandListener(OnActionExpandListener listener) {
            return this;
        }

        @Override
        public void setShowAsAction(int actionEnum) {
        }

        @Override
        public android.view.MenuItem setShowAsActionFlags(int actionEnum) {
            return this;
        }

        @Override
        public android.view.MenuItem setContentDescription(CharSequence contentDescription) {
            return this;
        }

        @Override
        public CharSequence getContentDescription() {
            return null;
        }

        @Override
        public android.view.MenuItem setTooltipText(CharSequence tooltipText) {
            return this;
        }

        @Override
        public CharSequence getTooltipText() {
            return null;
        }

        @Override
        public boolean requiresActionButton() {
            return false;
        }

        @Override
        public boolean requiresOverflow() {
            return false;
        }
        @Override
        public boolean collapseActionView() {
            return false;
        }
    }

    private android.view.Menu mMenu;

    /** AOSP 同形：标题/副标题状态面（直跑线会直接调 setTitle）。 */
    public void setTitle(CharSequence title) {
        mTitle = title;
    }

    public void setTitle(int resId) {
    }

    public CharSequence getTitle() {
        return mTitle;
    }

    public void setSubtitle(CharSequence subtitle) {
        mSubtitle = subtitle;
    }

    public void setSubtitle(int resId) {
    }

    public CharSequence getSubtitle() {
        return mSubtitle;
    }

    /**
     * AOSP 同形：设置导航（汉堡）图标。
     *
     * <p>此前两个重载都是空实现，图标状态从未落库，场景里导出的
     * mNavigationIconSet 恒为 0，宿主也就永远不画汉堡图标（实测 Toolbar
     * 子树为空、界面上没有导航按钮）。
     */
    public void setNavigationIcon(android.graphics.drawable.Drawable icon) {
        mNavigationIcon = icon;
        mNavigationIconSet = icon != null ? 1 : 0;
    }

    public void setNavigationIcon(int resId) {
        android.graphics.drawable.Drawable icon = null;
        if (resId != 0 && getContext() != null) {
            try {
                icon = getContext().getDrawable(resId);
            } catch (Throwable ignored) {
                icon = null;
            }
        }
        setNavigationIcon(icon);
        if (resId != 0) mNavigationIconSet = 1;  // 资源解析失败也记下"已设置"
    }

    public void setNavigationContentDescription(CharSequence description) {
    }

    public void setLogo(android.graphics.drawable.Drawable logo) {
    }

    public void setTitleTextColor(int color) {
    }

    public void setSubtitleTextColor(int color) {
    }

    public void setContentInsetStartWithNavigation(int insetStartWithNavigation) {
    }

    public void setContentInsetsAbsolute(int contentInsetLeft, int contentInsetRight) {
    }

    // ---- 其余常用公开面（appcompat / 直跑线夹具会直接调用）----

    private android.view.View.OnClickListener mNavigationClickListener;
    private android.graphics.drawable.Drawable mNavigationIcon;
    /** 1 = 已显式设置过导航图标（场景协议按此导出 kPropNavIcon）。 */
    private int mNavigationIconSet;
    private CharSequence mNavigationContentDescription;
    private android.graphics.drawable.Drawable mOverflowIcon;

    /**
     * 溢出（⋮）图标着色。AOSP 由主题 {@code ?attr/colorControlNormal} 决定，
     * lib 侧尚无主题属性解析，这里以 api21+ Material 浅色主题的等价值
     * （#666666）为默认，并开放 setter 供 guest 覆盖。
     */
    private int mOverflowIconTint = 0xFF666666;

    public void setOverflowIconTint(int color) {
        mOverflowIconTint = color;
    }

    public int getOverflowIconTint() {
        return mOverflowIconTint;
    }

    public void setNavigationOnClickListener(android.view.View.OnClickListener listener) {
        mNavigationClickListener = listener;
    }

    public android.graphics.drawable.Drawable getNavigationIcon() {
        return mNavigationIcon;
    }

    public CharSequence getNavigationContentDescription() {
        return mNavigationContentDescription;
    }

    public void setOverflowIcon(android.graphics.drawable.Drawable icon) {
        mOverflowIcon = icon;
    }

    public android.graphics.drawable.Drawable getOverflowIcon() {
        return mOverflowIcon;
    }

    public void inflateMenu(int resId) {
    }

    public void dismissPopupMenus() {
    }

    public boolean isOverflowMenuShowing() {
        return false;
    }

    public boolean showOverflowMenu() {
        return false;
    }

    public boolean hideOverflowMenu() {
        return false;
    }

    public void setPopupTheme(int resId) {
    }

    public int getPopupTheme() {
        return 0;
    }

    public void setCollapsible(boolean collapsible) {
    }

    public boolean isTitleTruncated() {
        return false;
    }

    public void setContentInsetStart(int insetStart) {
    }

    public void setContentInsetEnd(int insetEnd) {
    }

    public int getContentInsetStart() {
        return 0;
    }

    public int getContentInsetEnd() {
        return 0;
    }

    public android.view.View getNavigationView() {
        return null;
    }

    public void setSubtitleTextAppearance(android.content.Context context, int resId) {
    }

    public void setTitleTextAppearance(android.content.Context context, int resId) {
    }
}
