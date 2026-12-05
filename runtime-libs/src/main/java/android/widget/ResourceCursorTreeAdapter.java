package android.widget;

import android.content.Context;
import android.database.Cursor;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;

/** Inflates expandable cursor rows from layout resources. */
public abstract class ResourceCursorTreeAdapter extends CursorTreeAdapter {
    private final int mGroupLayout;
    private final int mCollapsedGroupLayout;
    private final int mChildLayout;
    private final int mLastChildLayout;
    private final LayoutInflater mInflater;

    public ResourceCursorTreeAdapter(Context context, Cursor cursor,
                                     int groupLayout, int childLayout) {
        this(context, cursor, groupLayout, groupLayout, childLayout, childLayout);
    }

    public ResourceCursorTreeAdapter(Context context, Cursor cursor,
                                     int groupLayout, int childLayout, int flags) {
        super(cursor, context, flags != 0);
        mGroupLayout = mCollapsedGroupLayout = groupLayout;
        mChildLayout = mLastChildLayout = childLayout;
        mInflater = LayoutInflater.from(context);
    }

    public ResourceCursorTreeAdapter(Context context, Cursor cursor,
                                     int collapsedGroupLayout, int expandedGroupLayout,
                                     int childLayout, int lastChildLayout) {
        super(cursor, context);
        mGroupLayout = expandedGroupLayout;
        mCollapsedGroupLayout = collapsedGroupLayout;
        mChildLayout = childLayout;
        mLastChildLayout = lastChildLayout;
        mInflater = LayoutInflater.from(context);
    }

    public View newChildView(Context context, Cursor cursor, boolean isLastChild,
                             ViewGroup parent) {
        return mInflater.inflate(isLastChild ? mLastChildLayout : mChildLayout, parent, false);
    }

    public View newGroupView(Context context, Cursor cursor, boolean isExpanded,
                             ViewGroup parent) {
        return mInflater.inflate(isExpanded ? mGroupLayout : mCollapsedGroupLayout, parent, false);
    }
}
