package android.view;

/**
 * Guest 侧 android.view.Menu（lib owner）。
 *
 * <p>只保留菜单状态面：项集合的大小/查找/增删。Toolbar.getMenu 与 appcompat
 * 的菜单构建链都以它为返回类型；缺定义会让直跑线在 getMenu 处 NoSuchMethodError。
 */
public interface Menu {

    int NONE = 0;
    int FIRST = 1;

    MenuItem add(CharSequence title);

    MenuItem add(int groupId, int itemId, int order, CharSequence title);

    MenuItem findItem(int id);

    int size();

    MenuItem getItem(int index);

    void removeItem(int id);

    void clear();

    boolean hasVisibleItems();
}
