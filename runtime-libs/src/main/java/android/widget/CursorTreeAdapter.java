package android.widget;

import android.content.Context;
import android.database.ContentObserver;
import android.database.Cursor;
import android.database.DataSetObserver;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/** Cursor-backed expandable adapter with per-group child cursors. */
public abstract class CursorTreeAdapter extends BaseExpandableListAdapter implements Filterable {
    protected Context mContext;
    protected Cursor mGroupCursor;
    protected boolean mAutoRequery;
    protected ChangeObserver mChangeObserver;
    protected DataSetObserver mDataSetObserver;
    protected Filter mCursorFilter;
    protected FilterQueryProvider mFilterQueryProvider;
    private final Map<Integer, Cursor> mChildrenCursors = new HashMap<>();
    private final Set<Integer> mExpandedGroups = new HashSet<>();
    private int mGroupIdColumnIndex;

    private class ChangeObserver extends ContentObserver {
        ChangeObserver() { super(new Handler(Looper.getMainLooper())); }
        @Override public boolean deliverSelfNotifications() { return true; }
        @Override public void onChange(boolean selfChange) {
            if (mAutoRequery && mGroupCursor != null && !mGroupCursor.isClosed()) {
                mGroupCursor.requery();
            }
            notifyDataSetChanged();
        }
    }

    private class MyDataSetObserver extends DataSetObserver {
        @Override public void onChanged() { notifyDataSetChanged(); }
        @Override public void onInvalidated() { notifyDataSetInvalidated(); }
    }

    public CursorTreeAdapter(Cursor cursor, Context context) {
        init(cursor, context, true);
    }

    public CursorTreeAdapter(Cursor cursor, Context context, boolean autoRequery) {
        init(cursor, context, autoRequery);
    }

    protected void init(Cursor cursor, Context context, boolean autoRequery) {
        mGroupCursor = cursor;
        mContext = context;
        mAutoRequery = autoRequery;
        mGroupIdColumnIndex = cursor == null ? -1 : cursor.getColumnIndex("_id");
        mChangeObserver = new ChangeObserver();
        mDataSetObserver = new MyDataSetObserver();
        if (cursor != null) {
            cursor.registerContentObserver(mChangeObserver);
            cursor.registerDataSetObserver(mDataSetObserver);
        }
    }

    protected abstract Cursor getChildrenCursor(Cursor groupCursor);
    protected abstract View newGroupView(Context context, Cursor groupCursor,
                                         boolean isExpanded, ViewGroup parent);
    protected abstract View newChildView(Context context, Cursor childCursor,
                                         boolean isLastChild, ViewGroup parent);
    protected abstract void bindGroupView(View view, Context context,
                                          Cursor groupCursor, boolean isExpanded);
    protected abstract void bindChildView(View view, Context context,
                                          Cursor childCursor, boolean isLastChild);

    public int getGroupCount() { return mGroupCursor == null ? 0 : mGroupCursor.getCount(); }
    public int getChildrenCount(int groupPosition) {
        Cursor child = getChildrenCursorAt(groupPosition);
        return child == null ? 0 : child.getCount();
    }

    public Cursor getGroup(int groupPosition) {
        if (mGroupCursor == null || !mGroupCursor.moveToPosition(groupPosition)) return null;
        return mGroupCursor;
    }

    public Cursor getChild(int groupPosition, int childPosition) {
        Cursor child = getChildrenCursorAt(groupPosition);
        return child != null && child.moveToPosition(childPosition) ? child : null;
    }

    public long getGroupId(int groupPosition) {
        Cursor group = getGroup(groupPosition);
        return group != null && mGroupIdColumnIndex >= 0
                ? group.getLong(mGroupIdColumnIndex) : groupPosition;
    }

    public long getChildId(int groupPosition, int childPosition) {
        Cursor child = getChild(groupPosition, childPosition);
        int idColumn = child == null ? -1 : child.getColumnIndex("_id");
        return idCol(child, idColumn, childPosition);
    }

    private static long idCol(Cursor cursor, int column, int fallback) {
        return cursor != null && column >= 0 ? cursor.getLong(column) : fallback;
    }

    public boolean hasStableIds() { return mGroupCursor != null && mGroupIdColumnIndex >= 0; }
    public boolean isChildSelectable(int groupPosition, int childPosition) { return true; }

    public View getGroupView(int groupPosition, boolean isExpanded,
                             View convertView, ViewGroup parent) {
        Cursor cursor = getGroup(groupPosition);
        if (cursor == null) return null;
        View view = convertView != null ? convertView
                : newGroupView(mContext, cursor, isExpanded, parent);
        bindGroupView(view, mContext, cursor, isExpanded);
        return view;
    }

    public View getChildView(int groupPosition, int childPosition,
                             boolean isLastChild, View convertView, ViewGroup parent) {
        Cursor cursor = getChild(groupPosition, childPosition);
        if (cursor == null) return null;
        View view = convertView != null ? convertView
                : newChildView(mContext, cursor, isLastChild, parent);
        bindChildView(view, mContext, cursor, isLastChild);
        return view;
    }

    public void onGroupExpanded(int groupPosition) {
        mExpandedGroups.add(groupPosition);
        getChildrenCursorAt(groupPosition);
    }

    public void onGroupCollapsed(int groupPosition) {
        mExpandedGroups.remove(groupPosition);
    }

    public void setChildrenCursor(int groupPosition, Cursor childrenCursor) {
        Cursor old = mChildrenCursors.put(groupPosition, childrenCursor);
        if (old != null && old != childrenCursor) old.close();
        notifyDataSetChanged();
    }

    public void setGroupCursor(Cursor cursor) {
        if (mGroupCursor != null) {
            mGroupCursor.unregisterContentObserver(mChangeObserver);
            mGroupCursor.unregisterDataSetObserver(mDataSetObserver);
        }
        mGroupCursor = cursor;
        mGroupIdColumnIndex = cursor == null ? -1 : cursor.getColumnIndex("_id");
        if (cursor != null) {
            cursor.registerContentObserver(mChangeObserver);
            cursor.registerDataSetObserver(mDataSetObserver);
        }
        closeChildren();
        notifyDataSetChanged();
    }

    public void changeCursor(Cursor cursor) { setGroupCursor(cursor); }
    public Cursor getCursor() { return mGroupCursor; }
    public String convertToString(Cursor cursor) {
        return cursor == null ? "" : cursor.toString();
    }

    @Override public void notifyDataSetChanged() {
        super.notifyDataSetChanged();
    }

    @Override public void notifyDataSetInvalidated() {
        super.notifyDataSetInvalidated();
    }

    public void notifyDataSetChanged(boolean releaseCursors) {
        if (releaseCursors) closeChildren();
        notifyDataSetChanged();
    }

    private Cursor getChildrenCursorAt(int groupPosition) {
        Cursor cached = mChildrenCursors.get(groupPosition);
        if (cached != null && !cached.isClosed()) return cached;
        Cursor group = getGroup(groupPosition);
        if (group == null) return null;
        Cursor children = getChildrenCursor(group);
        mChildrenCursors.put(groupPosition, children);
        return children;
    }

    private void closeChildren() {
        for (Cursor cursor : mChildrenCursors.values()) {
            if (cursor != null && !cursor.isClosed()) cursor.close();
        }
        mChildrenCursors.clear();
    }

    public Cursor runQueryOnBackgroundThread(CharSequence constraint) {
        return mFilterQueryProvider == null ? mGroupCursor
                : mFilterQueryProvider.runQuery(constraint);
    }
    public FilterQueryProvider getFilterQueryProvider() { return mFilterQueryProvider; }
    public void setFilterQueryProvider(FilterQueryProvider provider) {
        mFilterQueryProvider = provider;
    }
    public Filter getFilter() {
        if (mCursorFilter == null) {
            mCursorFilter = new Filter() {
                @Override protected FilterResults performFiltering(CharSequence constraint) {
                    FilterResults results = new FilterResults();
                    results.values = runQueryOnBackgroundThread(constraint);
                    results.count = results.values == null ? 0 : ((Cursor) results.values).getCount();
                    return results;
                }
                @Override protected void publishResults(CharSequence constraint,
                                                       FilterResults results) {
                    setGroupCursor(results == null ? null : (Cursor) results.values);
                }
            };
        }
        return mCursorFilter;
    }
}
