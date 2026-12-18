package android.widget;

/**
 * Guest 侧 android.widget.HeaderViewListAdapter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class HeaderViewListAdapter implements android.widget.WrapperListAdapter {

    public HeaderViewListAdapter() {
    }

    public HeaderViewListAdapter(java.util.ArrayList a0, java.util.ArrayList a1, android.widget.ListAdapter a2) {
    }

    public int getHeadersCount() {
        return 0;
    }

    public int getFootersCount() {
        return 0;
    }

    public boolean isEmpty() {
        return false;
    }

    public boolean removeHeader(android.view.View a0) {
        return false;
    }

    public boolean removeFooter(android.view.View a0) {
        return false;
    }

    public int getCount() {
        return 0;
    }

    public boolean areAllItemsEnabled() {
        return false;
    }

    public boolean isEnabled(int a0) {
        return false;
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

    public int getItemViewType(int a0) {
        return 0;
    }

    public int getViewTypeCount() {
        return 0;
    }

    public void registerDataSetObserver(android.database.DataSetObserver a0) {
    }

    public void unregisterDataSetObserver(android.database.DataSetObserver a0) {
    }

    public android.widget.Filter getFilter() {
        return null;
    }

    public android.widget.ListAdapter getWrappedAdapter() {
        return null;
    }
}
