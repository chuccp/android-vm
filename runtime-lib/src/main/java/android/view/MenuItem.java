package android.view;

import android.content.Intent;
import android.graphics.drawable.Drawable;

/**
 * Guest 侧 android.view.MenuItem（lib owner）。
 *
 * <p>保留 AOSP MenuItem 的通用状态/回调方法面（标题、图标、快捷方式、
 * action view、可见性等），供 appcompat/AndroidX 及业务菜单代码按标准
 * 接口契约调用。
 */
public interface MenuItem {

    int getItemId();

    int getGroupId();

    int getOrder();

    MenuItem setTitle(CharSequence title);

    MenuItem setTitle(int title);

    CharSequence getTitle();

    MenuItem setTitleCondensed(CharSequence title);

    CharSequence getTitleCondensed();

    MenuItem setIcon(Drawable icon);

    MenuItem setIcon(int iconRes);

    Drawable getIcon();

    MenuItem setIntent(Intent intent);

    Intent getIntent();

    MenuItem setShortcut(char numericChar, char alphaChar);

    MenuItem setNumericShortcut(char numericChar);

    char getNumericShortcut();

    MenuItem setAlphabeticShortcut(char alphaChar);

    char getAlphabeticShortcut();

    MenuItem setCheckable(boolean checkable);

    boolean isCheckable();

    MenuItem setChecked(boolean checked);

    boolean isChecked();

    MenuItem setVisible(boolean visible);

    boolean isVisible();

    MenuItem setEnabled(boolean enabled);

    boolean isEnabled();

    boolean hasSubMenu();

    MenuItem setOnMenuItemClickListener(OnMenuItemClickListener menuItemClickListener);

    /**
     * AOSP MenuItem.OnMenuItemClickListener 标准回调接口。
     */
    interface OnMenuItemClickListener {
        boolean onMenuItemClick(MenuItem item);
    }

    View getActionView();

    MenuItem setActionView(View view);

    MenuItem setActionView(int resId);

    boolean expandActionView();

    boolean collapseActionView();

    boolean isActionViewExpanded();

    MenuItem setOnActionExpandListener(OnActionExpandListener listener);

    /**
     * AOSP MenuItem.OnActionExpandListener 标准回调接口。
     */
    interface OnActionExpandListener {
        boolean onMenuItemActionExpand(MenuItem item);

        boolean onMenuItemActionCollapse(MenuItem item);
    }

    MenuItem setShowAsAction(int actionEnum);

    MenuItem setShowAsActionFlags(int actionEnum);

    MenuItem setContentDescription(CharSequence contentDescription);

    CharSequence getContentDescription();

    MenuItem setTooltipText(CharSequence tooltipText);

    CharSequence getTooltipText();

    boolean requiresActionButton();

    boolean requiresOverflow();
}
