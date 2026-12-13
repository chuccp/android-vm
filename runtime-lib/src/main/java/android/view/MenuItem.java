package android.view;

import android.graphics.drawable.Drawable;

/**
 * Guest 侧 android.view.MenuItem（lib owner）。
 *
 * <p>只保留菜单项状态面（标题/图标/勾选/可见性）。Toolbar 与 appcompat 的
 * 监听器接口都以它为参数类型；缺定义会让实现该接口的合成 lambda 在
 * DefineClass 阶段失败（实证：MainActivity$$ExternalSyntheticLambda51 因
 * "interface not found: Landroid/widget/Toolbar$OnMenuItemClickListener;" 失败）。
 */
public interface MenuItem {

    int getItemId();

    int getGroupId();

    int getOrder();

    MenuItem setTitle(CharSequence title);

    MenuItem setTitle(int title);

    CharSequence getTitle();

    MenuItem setIcon(Drawable icon);

    MenuItem setIcon(int iconRes);

    Drawable getIcon();

    MenuItem setVisible(boolean visible);

    boolean isVisible();

    MenuItem setEnabled(boolean enabled);

    boolean isEnabled();

    MenuItem setCheckable(boolean checkable);

    boolean isCheckable();

    MenuItem setChecked(boolean checked);

    boolean isChecked();

    boolean collapseActionView();
}
