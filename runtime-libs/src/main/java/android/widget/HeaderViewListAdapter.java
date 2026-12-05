package android.widget;

import android.database.DataSetObserver;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;

/** Prepends header rows and appends footer rows to a wrapped ListAdapter. */
public class HeaderViewListAdapter implements WrapperListAdapter, Filterable {
    private final ArrayList<ListView.FixedViewInfo> mHeaderViewInfos;
    private final ArrayList<ListView.FixedViewInfo> mFooterViewInfos;
    private final ListAdapter mAdapter;
    private boolean mAreAllFixedViewsSelectable;

    public HeaderViewListAdapter(ArrayList<ListView.FixedViewInfo> headerViewInfos,
                                 ArrayList<ListView.FixedViewInfo> footerViewInfos,
                                 ListAdapter adapter) {
        mHeaderViewInfos = headerViewInfos == null
                ? new ArrayList<ListView.FixedViewInfo>() : headerViewInfos;
        mFooterViewInfos = footerViewInfos == null
                ? new ArrayList<ListView.FixedViewInfo>() : footerViewInfos;
        mAdapter = adapter;
        mAreAllFixedViewsSelectable = areAllListInfosSelectable(mHeaderViewInfos)
                && areAllListInfosSelectable(mFooterViewInfos);
    }

    public int getHeadersCount() { return mHeaderViewInfos.size(); }
    public int getFootersCount() { return mFooterViewInfos.size(); }
    public ListAdapter getWrappedAdapter() { return mAdapter; }
    public boolean isEmpty() { return mAdapter == null || mAdapter.isEmpty(); }
    public int getCount() {
        return getHeadersCount() + getFootersCount()
                + (mAdapter == null ? 0 : mAdapter.getCount());
    }

    public boolean areAllItemsEnabled() {
        return mAreAllFixedViewsSelectable && (mAdapter == null || mAdapter.areAllItemsEnabled());
    }

    public boolean isEnabled(int position) {
        int headers = getHeadersCount();
        if (position < headers) return mHeaderViewInfos.get(position).isSelectable;
        int adapterPosition = position - headers;
        if (mAdapter != null && adapterPosition < mAdapter.getCount()) {
            return mAdapter.isEnabled(adapterPosition);
        }
        int footer = position - headers - (mAdapter == null ? 0 : mAdapter.getCount());
        return footer >= 0 && footer < getFootersCount()
                && mFooterViewInfos.get(footer).isSelectable;
    }

    public Object getItem(int position) {
        int headers = getHeadersCount();
        if (position < headers) return mHeaderViewInfos.get(position).data;
        int adapterPosition = position - headers;
        if (mAdapter != null && adapterPosition < mAdapter.getCount()) {
            return mAdapter.getItem(adapterPosition);
        }
        int footer = position - headers - (mAdapter == null ? 0 : mAdapter.getCount());
        return footer >= 0 && footer < getFootersCount()
                ? mFooterViewInfos.get(footer).data : null;
    }

    public long getItemId(int position) {
        int headers = getHeadersCount();
        if (mAdapter != null) {
            int adapterPosition = position - headers;
            if (adapterPosition >= 0 && adapterPosition < mAdapter.getCount()) {
                return mAdapter.getItemId(adapterPosition);
            }
        }
        return -1L;
    }

    public View getView(int position, View convertView, ViewGroup parent) {
        int headers = getHeadersCount();
        if (position < headers) return mHeaderViewInfos.get(position).view;
        int adapterPosition = position - headers;
        if (mAdapter != null && adapterPosition < mAdapter.getCount()) {
            return mAdapter.getView(adapterPosition, convertView, parent);
        }
        int footer = position - headers - (mAdapter == null ? 0 : mAdapter.getCount());
        return footer >= 0 && footer < getFootersCount()
                ? mFooterViewInfos.get(footer).view : null;
    }

    public int getItemViewType(int position) {
        int headers = getHeadersCount();
        if (position < headers) return Adapter.IGNORE_ITEM_VIEW_TYPE;
        int adapterPosition = position - headers;
        if (mAdapter != null && adapterPosition < mAdapter.getCount()) {
            return mAdapter.getItemViewType(adapterPosition);
        }
        return Adapter.IGNORE_ITEM_VIEW_TYPE;
    }

    public int getViewTypeCount() {
        return mAdapter == null ? 1 : mAdapter.getViewTypeCount();
    }

    public boolean hasStableIds() { return mAdapter != null && mAdapter.hasStableIds(); }
    public void registerDataSetObserver(DataSetObserver observer) {
        if (mAdapter != null) mAdapter.registerDataSetObserver(observer);
    }
    public void unregisterDataSetObserver(DataSetObserver observer) {
        if (mAdapter != null) mAdapter.unregisterDataSetObserver(observer);
    }
    public Filter getFilter() { return mAdapter instanceof Filterable ? ((Filterable) mAdapter).getFilter() : null; }

    public boolean removeHeader(View v) {
        for (int i = 0; i < mHeaderViewInfos.size(); i++) {
            if (mHeaderViewInfos.get(i).view == v) {
                mHeaderViewInfos.remove(i);
                return true;
            }
        }
        return false;
    }

    public boolean removeFooter(View v) {
        for (int i = 0; i < mFooterViewInfos.size(); i++) {
            if (mFooterViewInfos.get(i).view == v) {
                mFooterViewInfos.remove(i);
                return true;
            }
        }
        return false;
    }

    private static boolean areAllListInfosSelectable(ArrayList<ListView.FixedViewInfo> infos) {
        for (ListView.FixedViewInfo info : infos) if (!info.isSelectable) return false;
        return true;
    }
}
