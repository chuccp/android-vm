package android.widget;

import android.content.Context;
import android.database.Cursor;
import android.view.View;

/** Maps group and child cursor columns to views. */
public abstract class SimpleCursorTreeAdapter extends ResourceCursorTreeAdapter {
    public interface ViewBinder {
        boolean setViewValue(View view, Cursor cursor, int columnIndex);
    }

    private final String[] mGroupFrom;
    private final int[] mGroupTo;
    private final String[] mChildFrom;
    private final int[] mChildTo;
    private ViewBinder mViewBinder;

    public SimpleCursorTreeAdapter(Context context, Cursor cursor,
                                   int groupLayout, int childLayout,
                                   String[] groupFrom, int[] groupTo,
                                   String[] childFrom, int[] childTo) {
        super(context, cursor, groupLayout, childLayout);
        mGroupFrom = groupFrom;
        mGroupTo = groupTo;
        mChildFrom = childFrom;
        mChildTo = childTo;
    }

    public SimpleCursorTreeAdapter(Context context, Cursor cursor,
                                   int collapsedGroupLayout, int expandedGroupLayout,
                                   String[] groupFrom, int[] groupTo,
                                   int childLayout, int lastChildLayout,
                                   String[] childFrom, int[] childTo) {
        super(context, cursor, collapsedGroupLayout, expandedGroupLayout,
                childLayout, lastChildLayout);
        mGroupFrom = groupFrom;
        mGroupTo = groupTo;
        mChildFrom = childFrom;
        mChildTo = childTo;
    }

    public SimpleCursorTreeAdapter(Context context, Cursor cursor,
                                   int collapsedGroupLayout, int expandedGroupLayout,
                                   String[] groupFrom, int[] groupTo,
                                   int childLayout,
                                   String[] childFrom, int[] childTo) {
        super(context, cursor, collapsedGroupLayout, expandedGroupLayout,
                childLayout, childLayout);
        mGroupFrom = groupFrom;
        mGroupTo = groupTo;
        mChildFrom = childFrom;
        mChildTo = childTo;
    }

    public SimpleCursorTreeAdapter(Context context, Cursor cursor,
                                   int groupLayout, String[] groupFrom, int[] groupTo,
                                   int childLayout, String[] childFrom, int[] childTo) {
        super(context, cursor, groupLayout, childLayout);
        mGroupFrom = groupFrom;
        mGroupTo = groupTo;
        mChildFrom = childFrom;
        mChildTo = childTo;
    }

    protected void bindChildView(View view, Context context, Cursor cursor,
                                 boolean isLastChild) {
        bind(view, cursor, mChildFrom, mChildTo);
    }

    protected void bindGroupView(View view, Context context, Cursor cursor,
                                 boolean isExpanded) {
        bind(view, cursor, mGroupFrom, mGroupTo);
    }

    private void bind(View view, Cursor cursor, String[] from, int[] to) {
        for (int i = 0; i < to.length; i++) {
            View child = view.findViewById(to[i]);
            if (child == null) continue;
            int column = cursor.getColumnIndex(from[i]);
            String value = column < 0 ? null : cursor.getString(column);
            if (mViewBinder != null && mViewBinder.setViewValue(child, cursor, column)) continue;
            if (child instanceof TextView) setViewText((TextView) child, value);
            else if (child instanceof ImageView) setViewImage((ImageView) child, value);
        }
    }

    protected void setViewImage(ImageView view, String value) {
        if (value == null) view.setImageDrawable(null);
        else {
            try { view.setImageResource(Integer.parseInt(value)); }
            catch (NumberFormatException ignored) { view.setImageURI(android.net.Uri.parse(value)); }
        }
    }

    public void setViewText(TextView view, String text) { view.setText(text); }
    public ViewBinder getViewBinder() { return mViewBinder; }
    public void setViewBinder(ViewBinder binder) { mViewBinder = binder; }
}
