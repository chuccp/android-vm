package android.widget;

import android.content.Context;
import android.content.res.Resources;
import android.database.ContentObserver;
import android.database.Cursor;
import android.database.DataSetObserver;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;

/** Base cursor-backed adapter with filtering and observer transfer semantics. */
public abstract class CursorAdapter extends BaseAdapter
        implements Filterable, ThemedSpinnerAdapter {
    public static final int FLAG_AUTO_REQUERY = 0x1;
    public static final int FLAG_REGISTER_CONTENT_OBSERVER = 0x2;

    protected Context mContext;
    protected Cursor mCursor;
    protected int mRowIDColumn;
    protected boolean mDataValid;
    protected boolean mAutoRequery;
    protected ChangeObserver mChangeObserver;
    protected DataSetObserver mDataSetObserver;
    protected Filter mCursorFilter;
    protected FilterQueryProvider mFilterQueryProvider;
    private Resources.Theme mDropDownTheme;

    private class ChangeObserver extends ContentObserver {
        ChangeObserver() { super(new Handler(Looper.getMainLooper())); }
        @Override public boolean deliverSelfNotifications() { return true; }
        @Override public void onChange(boolean selfChange) { onContentChanged(); }
    }

    private class MyDataSetObserver extends DataSetObserver {
        @Override public void onChanged() {
            mDataValid = true;
            notifyDataSetChanged();
        }
        @Override public void onInvalidated() {
            mDataValid = false;
            notifyDataSetInvalidated();
        }
    }

    public CursorAdapter(Context context, Cursor c) {
        init(context, c, FLAG_AUTO_REQUERY);
    }

    public CursorAdapter(Context context, Cursor c, boolean autoRequery) {
        init(context, c, autoRequery ? FLAG_AUTO_REQUERY : FLAG_REGISTER_CONTENT_OBSERVER);
    }

    public CursorAdapter(Context context, Cursor c, int flags) {
        init(context, c, flags);
    }

    protected void init(Context context, Cursor c, int flags) {
        mContext = context;
        mCursor = c;
        mAutoRequery = (flags & FLAG_AUTO_REQUERY) != 0;
        int observerFlags = flags & (FLAG_AUTO_REQUERY | FLAG_REGISTER_CONTENT_OBSERVER);
        if (observerFlags == FLAG_REGISTER_CONTENT_OBSERVER) {
            mChangeObserver = new ChangeObserver();
            mDataSetObserver = new MyDataSetObserver();
        } else if (observerFlags == FLAG_AUTO_REQUERY) {
            mDataSetObserver = new MyDataSetObserver();
        }
        if ((flags & FLAG_AUTO_REQUERY) != 0) mAutoRequery = true;
        mDataValid = c != null;
        mRowIDColumn = c == null ? -1 : c.getColumnIndex("_id");
        if (c != null) {
            if (mChangeObserver != null) c.registerContentObserver(mChangeObserver);
            if (mDataSetObserver != null) c.registerDataSetObserver(mDataSetObserver);
        }
    }

    public abstract View newView(Context context, Cursor cursor, ViewGroup parent);

    public abstract void bindView(View view, Context context, Cursor cursor);

    public View newDropDownView(Context context, Cursor cursor, ViewGroup parent) {
        return newView(context, cursor, parent);
    }

    public View getView(int position, View convertView, ViewGroup parent) {
        if (!mDataValid || !mCursor.moveToPosition(position)) {
            throw new IllegalStateException("this should only be called when the cursor is valid");
        }
        View view = convertView;
        if (view == null) view = newView(mContext, mCursor, parent);
        bindView(view, mContext, mCursor);
        return view;
    }

    public View getDropDownView(int position, View convertView, ViewGroup parent) {
        if (!mDataValid || !mCursor.moveToPosition(position)) return null;
        View view = convertView;
        if (view == null) view = newDropDownView(mContext, mCursor, parent);
        bindView(view, mContext, mCursor);
        return view;
    }

    public int getCount() { return mDataValid && mCursor != null ? mCursor.getCount() : 0; }
    public Object getItem(int position) {
        return mDataValid && mCursor != null && mCursor.moveToPosition(position) ? mCursor : null;
    }
    public long getItemId(int position) {
        if (!mDataValid || mCursor == null || !mCursor.moveToPosition(position)) return 0L;
        return mRowIDColumn >= 0 ? mCursor.getLong(mRowIDColumn) : position;
    }
    public boolean hasStableIds() {
        return mRowIDColumn >= 0 && mCursor != null;
    }

    public Cursor getCursor() { return mCursor; }

    public Cursor swapCursor(Cursor newCursor) {
        if (newCursor == mCursor) return null;
        Cursor old = mCursor;
        if (old != null) {
            if (mChangeObserver != null) old.unregisterContentObserver(mChangeObserver);
            if (mDataSetObserver != null) old.unregisterDataSetObserver(mDataSetObserver);
        }
        mCursor = newCursor;
        mDataValid = newCursor != null;
        mRowIDColumn = newCursor == null ? -1 : newCursor.getColumnIndex("_id");
        if (newCursor != null) {
            if (mChangeObserver != null) newCursor.registerContentObserver(mChangeObserver);
            if (mDataSetObserver != null) newCursor.registerDataSetObserver(mDataSetObserver);
            notifyDataSetChanged();
        } else {
            notifyDataSetInvalidated();
        }
        return old;
    }

    public void changeCursor(Cursor cursor) {
        Cursor old = swapCursor(cursor);
        if (old != null) old.close();
    }

    public CharSequence convertToString(Cursor cursor) {
        return cursor == null ? "" : cursor.toString();
    }

    protected void onContentChanged() {
        if (mAutoRequery && mCursor != null && !mCursor.isClosed()) {
            mDataValid = mCursor.requery();
        }
    }

    public Cursor runQueryOnBackgroundThread(CharSequence constraint) {
        return mFilterQueryProvider == null ? mCursor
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
                    results.count = results.values == null ? 0
                            : ((Cursor) results.values).getCount();
                    return results;
                }
                @Override protected void publishResults(CharSequence constraint,
                                                       FilterResults results) {
                    Cursor cursor = results == null ? null : (Cursor) results.values;
                    if (results != null && results.count > 0) {
                        mDataValid = true;
                        swapCursor(cursor);
                    } else {
                        notifyDataSetInvalidated();
                    }
                }
            };
        }
        return mCursorFilter;
    }

    public Resources.Theme getDropDownViewTheme() { return mDropDownTheme; }
    public void setDropDownViewTheme(Resources.Theme theme) { mDropDownTheme = theme; }
}
