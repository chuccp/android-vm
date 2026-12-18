package android.widget;

import android.content.Context;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/**
 * Guest 侧 android.widget.PopupMenu（lib owner）。
 *
 * <p>此前 lib 里没有这个类：guest 调 {@code new PopupMenu(this, anchor)} 直接抛
 * {@code NoClassDefFoundError: android.widget.PopupMenu}（实测日志
 * {@code DexVmTouch: dispatch failed … ClassNotFoundException: android.widget.PopupMenu}），
 * Dialogs 段的 SHOW POPUPMENU 点了没有任何反应。
 *
 * <p>菜单本体归宿主：这里只维护项集合，{@link #show()} 经 {@link VmHostPopupMenu}
 * 把锚点与项文本交给宿主物化真弹层菜单。
 */
public class PopupMenu {

    /** AOSP 同形：菜单项点击回调。 */
    public interface OnMenuItemClickListener {
        boolean onMenuItemClick(MenuItem item);
    }

    /**
     * AOSP 同形：弹层关闭回调。
     *
     * <p>缺这个嵌套接口时，guest 里实现它的合成 lambda 会在 DefineClass 阶段失败
     * （实测 {@code NoClassDefFoundError: MainActivity$$ExternalSyntheticLambda1;
     * interface not found: Landroid/widget/PopupMenu$OnDismissListener;}），
     * 整个点击分发随之中断。
     */
    public interface OnDismissListener {
        void onDismiss(PopupMenu menu);
    }

    private OnDismissListener mDismissListener;

    public void setOnDismissListener(OnDismissListener listener) {
        mDismissListener = listener;
    }

    private final Context mContext;
    private final View mAnchor;
    private final SimpleMenu mMenu = new SimpleMenu();
    private OnMenuItemClickListener mListener;

    public PopupMenu(Context context, View anchor) {
        mContext = context;
        mAnchor = anchor;
    }

    public Menu getMenu() {
        return mMenu;
    }

    public void setOnMenuItemClickListener(OnMenuItemClickListener listener) {
        mListener = listener;
    }

    public void inflate(int menuRes) {
        // 资源菜单由 VM 资源缝解析，这里没有可直接取用的项集合，保留空实现。
    }

    public void show() {
        final int count = mMenu.size();
        final String[] items = new String[count];
        for (int i = 0; i < count; i++) {
            MenuItem item = mMenu.getItem(i);
            CharSequence title = item == null ? null : item.getTitle();
            items[i] = title == null ? "" : title.toString();
        }
        VmHostPopupMenu.showMenu(this, mAnchor, items);
    }

    public void dismiss() {
        VmHostPopupMenu.dismissMenu(this);
    }

    /**
     * 宿主回灌入口：菜单项被点击（VM 侧 InjectGuestObjectPopup kind=0 调用）。
     *
     * <p>缺这个入口时宿主的点击事件派发不到 guest，菜单点了没反应。
     */
    public void onHostMenuItemClick(int index) {
        MenuItem item = mMenu.getItem(index);
        boolean handled = false;
        if (mListener != null && item != null) {
            handled = mListener.onMenuItemClick(item);
        }
        dismiss();
        if (!handled && mDismissListener != null) mDismissListener.onDismiss(this);
    }

    /** 宿主回灌入口：宿主侧关闭了浮层（外点关闭）。 */
    public void onHostDismissed() {
        if (mDismissListener != null) mDismissListener.onDismiss(this);
    }

    /** 最小菜单实现：只维护项列表与标题。 */
    private static final class SimpleMenu implements Menu {

        private final List<MenuItem> mItems = new ArrayList<>();

        @Override
        public MenuItem add(CharSequence title) {
            Item item = new Item(mItems.size() + 1, title);
            mItems.add(item);
            return item;
        }

        @Override
        public MenuItem add(int groupId, int itemId, int order, CharSequence title) {
            Item item = new Item(itemId, title);
            mItems.add(item);
            return item;
        }

        @Override
        public MenuItem findItem(int id) {
            for (MenuItem item : mItems) {
                if (item.getItemId() == id) return item;
            }
            return null;
        }

        @Override
        public int size() {
            return mItems.size();
        }

        @Override
        public MenuItem getItem(int index) {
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
            for (MenuItem item : mItems) {
                if (item.isVisible()) return true;
            }
            return false;
        }
    }

    /** 最小菜单项：标题 + 状态位。 */
    private static final class Item implements MenuItem {

        private final int mId;
        private CharSequence mTitle;
        private boolean mVisible = true;
        private boolean mEnabled = true;
        private boolean mCheckable;
        private boolean mChecked;
        private android.graphics.drawable.Drawable mIcon;

        Item(int id, CharSequence title) {
            mId = id;
            mTitle = title == null ? "" : title;
        }

        @Override
        public int getItemId() {
            return mId;
        }

        @Override
        public int getGroupId() {
            return 0;
        }

        @Override
        public int getOrder() {
            return mId;
        }

        @Override
        public MenuItem setTitle(CharSequence title) {
            mTitle = title == null ? "" : title;
            return this;
        }

        @Override
        public MenuItem setTitle(int title) {
            return this;
        }

        @Override
        public CharSequence getTitle() {
            return mTitle;
        }

        @Override
        public MenuItem setIcon(android.graphics.drawable.Drawable icon) {
            mIcon = icon;
            return this;
        }

        @Override
        public MenuItem setIcon(int iconRes) {
            return this;
        }

        @Override
        public android.graphics.drawable.Drawable getIcon() {
            return mIcon;
        }

        @Override
        public MenuItem setVisible(boolean visible) {
            mVisible = visible;
            return this;
        }

        @Override
        public boolean isVisible() {
            return mVisible;
        }

        @Override
        public MenuItem setEnabled(boolean enabled) {
            mEnabled = enabled;
            return this;
        }

        @Override
        public boolean isEnabled() {
            return mEnabled;
        }

        @Override
        public MenuItem setCheckable(boolean checkable) {
            mCheckable = checkable;
            return this;
        }

        @Override
        public boolean isCheckable() {
            return mCheckable;
        }

        @Override
        public MenuItem setChecked(boolean checked) {
            mChecked = checked;
            return this;
        }

        @Override
        public boolean isChecked() {
            return mChecked;
        }


        @Override
        public MenuItem setTitleCondensed(CharSequence title) {
            return this;
        }

        @Override
        public CharSequence getTitleCondensed() {
            return mTitle;
        }

        @Override
        public MenuItem setIntent(android.content.Intent intent) {
            return this;
        }

        @Override
        public android.content.Intent getIntent() {
            return null;
        }

        @Override
        public MenuItem setShortcut(char numericChar, char alphaChar) {
            return this;
        }

        @Override
        public MenuItem setNumericShortcut(char numericChar) {
            return this;
        }

        @Override
        public char getNumericShortcut() {
            return 0;
        }

        @Override
        public MenuItem setAlphabeticShortcut(char alphaChar) {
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
        public MenuItem setOnMenuItemClickListener(OnMenuItemClickListener menuItemClickListener) {
            return this;
        }

        @Override
        public android.view.View getActionView() {
            return null;
        }

        @Override
        public MenuItem setActionView(android.view.View view) {
            return this;
        }

        @Override
        public MenuItem setActionView(int resId) {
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
        public MenuItem setOnActionExpandListener(OnActionExpandListener listener) {
            return this;
        }

        @Override
        public MenuItem setShowAsAction(int actionEnum) {
            return this;
        }

        @Override
        public MenuItem setShowAsActionFlags(int actionEnum) {
            return this;
        }

        @Override
        public MenuItem setContentDescription(CharSequence contentDescription) {
            return this;
        }

        @Override
        public CharSequence getContentDescription() {
            return null;
        }

        @Override
        public MenuItem setTooltipText(CharSequence tooltipText) {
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
}
