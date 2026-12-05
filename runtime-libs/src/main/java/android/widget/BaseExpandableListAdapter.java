package android.widget;

import android.database.DataSetObservable;

/** Observable base implementation for expandable-list adapters. */
public abstract class BaseExpandableListAdapter
        implements ExpandableListAdapter, HeterogeneousExpandableList {
    private final DataSetObservable observable = new DataSetObservable();

    public void registerDataSetObserver(android.database.DataSetObserver observer) {
        observable.registerObserver(observer);
    }

    public void unregisterDataSetObserver(android.database.DataSetObserver observer) {
        observable.unregisterObserver(observer);
    }

    public void notifyDataSetChanged() {
        observable.notifyChanged();
    }

    public void notifyDataSetInvalidated() {
        observable.notifyInvalidated();
    }

    public boolean areAllItemsEnabled() {
        return true;
    }

    public boolean isEmpty() {
        return getGroupCount() == 0;
    }

    public void onGroupExpanded(int groupPosition) {
    }

    public void onGroupCollapsed(int groupPosition) {
    }

    public long getCombinedGroupId(long groupId) {
        return groupId & 0x00000000FFFFFFFFL;
    }

    public long getCombinedChildId(long groupId, long childId) {
        return 0x8000000000000000L
                | ((groupId & 0x7FFFFFFFL) << 32)
                | (childId & 0xFFFFFFFFL);
    }

    public int getGroupType(int groupPosition) {
        return 0;
    }

    public int getChildType(int groupPosition, int childPosition) {
        return 0;
    }

    public int getGroupTypeCount() {
        return 1;
    }

    public int getChildTypeCount() {
        return 1;
    }
}
