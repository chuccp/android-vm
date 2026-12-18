package android.widget;

/**
 * Guest 侧 android.widget.CursorAdapter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CursorAdapter extends android.widget.BaseAdapter implements android.widget.Filterable {

    public static final int FLAG_AUTO_REQUERY = 1;
    public static final int FLAG_REGISTER_CONTENT_OBSERVER = 2;

    public CursorAdapter() {
    }

    public CursorAdapter(android.content.Context a0, android.database.Cursor a1) {
    }

    public CursorAdapter(android.content.Context a0, android.database.Cursor a1, boolean a2) {
    }

    public CursorAdapter(android.content.Context a0, android.database.Cursor a1, int a2) {
    }

    public void init(android.content.Context a0, android.database.Cursor a1, boolean a2) {
    }

    public void setDropDownViewTheme(android.content.res.Resources.Theme a0) {
    }

    public android.content.res.Resources.Theme getDropDownViewTheme() {
        return null;
    }

    public android.database.Cursor getCursor() {
        return null;
    }

    public int getCount() {
        return 0;
    }

    public java.lang.Object getItem(int a0) {
        return null;
    }

    public long getItemId(int a0) {
        return 0L;
    }

    public boolean hasStableIds() {
        return false;
    }

    public android.view.View getView(int a0, android.view.View a1, android.view.ViewGroup a2) {
        return null;
    }

    public android.view.View getDropDownView(int a0, android.view.View a1, android.view.ViewGroup a2) {
        return null;
    }

    public android.view.View newView(android.content.Context a0, android.database.Cursor a1, android.view.ViewGroup a2) {
        return null;
    }

    public android.view.View newDropDownView(android.content.Context a0, android.database.Cursor a1, android.view.ViewGroup a2) {
        return null;
    }

    public void bindView(android.view.View a0, android.content.Context a1, android.database.Cursor a2) {
    }

    public void changeCursor(android.database.Cursor a0) {
    }

    public android.database.Cursor swapCursor(android.database.Cursor a0) {
        return null;
    }

    public java.lang.CharSequence convertToString(android.database.Cursor a0) {
        return null;
    }

    public android.database.Cursor runQueryOnBackgroundThread(java.lang.CharSequence a0) {
        return null;
    }

    public android.widget.Filter getFilter() {
        return null;
    }

    public android.widget.FilterQueryProvider getFilterQueryProvider() {
        return null;
    }

    public void setFilterQueryProvider(android.widget.FilterQueryProvider a0) {
    }

    public void onContentChanged() {
    }
}
