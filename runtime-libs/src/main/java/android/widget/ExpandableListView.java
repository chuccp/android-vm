package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;

/** Expandable two-level list that flattens groups and expanded children. */
public class ExpandableListView extends ListView {
    public static final int CHILD_INDICATOR_INHERIT = -1;
    public static final int PACKED_POSITION_TYPE_NULL = 2;
    public static final int PACKED_POSITION_TYPE_GROUP = 0;
    public static final int PACKED_POSITION_TYPE_CHILD = 1;
    public static final long PACKED_POSITION_VALUE_NULL = 0x00000000FFFFFFFFL;

    public interface OnGroupClickListener {
        boolean onGroupClick(ExpandableListView parent, View v, int groupPosition, long id);
    }

    public interface OnChildClickListener {
        boolean onChildClick(ExpandableListView parent, View v,
                             int groupPosition, int childPosition, long id);
    }

    public interface OnGroupCollapseListener {
        void onGroupCollapse(int groupPosition);
    }

    public interface OnGroupExpandListener {
        void onGroupExpand(int groupPosition);
    }

    private ExpandableListAdapter expandableAdapter;
    private boolean[] expanded = new boolean[0];
    private final ArrayList<Integer> flatGroups = new ArrayList<Integer>();
    private final ArrayList<Integer> flatChildren = new ArrayList<Integer>();
    private OnGroupClickListener groupClickListener;
    private OnChildClickListener childClickListener;
    private OnGroupCollapseListener collapseListener;
    private OnGroupExpandListener expandListener;
    private final FlatAdapter flatAdapter = new FlatAdapter();

    public ExpandableListView(Context context) {
        super(context);
    }

    public ExpandableListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr,
                              int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    public void setAdapter(ExpandableListAdapter adapter) {
        expandableAdapter = adapter;
        expanded = new boolean[adapter != null ? adapter.getGroupCount() : 0];
        rebuildFlatRows();
        super.setAdapter(adapter == null ? null : flatAdapter);
    }

    @Override
    public void setAdapter(ListAdapter adapter) {
        expandableAdapter = null;
        super.setAdapter(adapter);
    }

    public ExpandableListAdapter getExpandableListAdapter() {
        return expandableAdapter;
    }

    public boolean expandGroup(int groupPosition) {
        return expandGroup(groupPosition, false);
    }

    public boolean expandGroup(int groupPosition, boolean animate) {
        if (expandableAdapter == null || groupPosition < 0
                || groupPosition >= expanded.length || expanded[groupPosition]) {
            return false;
        }
        expanded[groupPosition] = true;
        expandableAdapter.onGroupExpanded(groupPosition);
        if (expandListener != null) expandListener.onGroupExpand(groupPosition);
        rebuild();
        return true;
    }

    public boolean collapseGroup(int groupPosition) {
        if (expandableAdapter == null || groupPosition < 0
                || groupPosition >= expanded.length || !expanded[groupPosition]) {
            return false;
        }
        expanded[groupPosition] = false;
        expandableAdapter.onGroupCollapsed(groupPosition);
        if (collapseListener != null) collapseListener.onGroupCollapse(groupPosition);
        rebuild();
        return true;
    }

    public boolean isGroupExpanded(int groupPosition) {
        return groupPosition >= 0 && groupPosition < expanded.length
                && expanded[groupPosition];
    }

    public long getExpandableListPosition(int flatListPosition) {
        if (flatListPosition < 0 || flatListPosition >= flatGroups.size()) {
            return PACKED_POSITION_VALUE_NULL;
        }
        int child = flatChildren.get(flatListPosition);
        return child < 0
                ? getPackedPositionForGroup(flatGroups.get(flatListPosition))
                : getPackedPositionForChild(
                        flatGroups.get(flatListPosition), child);
    }

    public int getFlatListPosition(long packedPosition) {
        int group = getPackedPositionGroup(packedPosition);
        int child = getPackedPositionChild(packedPosition);
        for (int i = 0; i < flatGroups.size(); i++) {
            if (flatGroups.get(i) == group && flatChildren.get(i) == child) return i;
        }
        return -1;
    }

    public static long getPackedPositionForGroup(int groupPosition) {
        return ((long) groupPosition) << 32;
    }

    public static long getPackedPositionForChild(int groupPosition, int childPosition) {
        return (((long) groupPosition) << 32)
                | ((childPosition + 1L) & 0xFFFFFFFFL);
    }

    public static int getPackedPositionType(long packedPosition) {
        if (packedPosition == PACKED_POSITION_VALUE_NULL) {
            return PACKED_POSITION_TYPE_NULL;
        }
        return (packedPosition & 0xFFFFFFFFL) == 0
                ? PACKED_POSITION_TYPE_GROUP : PACKED_POSITION_TYPE_CHILD;
    }

    public static int getPackedPositionGroup(long packedPosition) {
        return getPackedPositionType(packedPosition) == PACKED_POSITION_TYPE_NULL
                ? -1 : (int) (packedPosition >> 32);
    }

    public static int getPackedPositionChild(long packedPosition) {
        return getPackedPositionType(packedPosition) == PACKED_POSITION_TYPE_CHILD
                ? (int) (packedPosition & 0xFFFFFFFFL) - 1 : -1;
    }

    public void setOnGroupClickListener(OnGroupClickListener listener) {
        groupClickListener = listener;
    }

    public void setOnChildClickListener(OnChildClickListener listener) {
        childClickListener = listener;
    }

    public void setOnGroupCollapseListener(OnGroupCollapseListener listener) {
        collapseListener = listener;
    }

    public void setOnGroupExpandListener(OnGroupExpandListener listener) {
        expandListener = listener;
    }

    public boolean setSelectedChild(int groupPosition, int childPosition,
                                    boolean shouldExpandGroup) {
        if (expandableAdapter == null || childPosition < 0
                || childPosition >= expandableAdapter.getChildrenCount(groupPosition)) {
            return false;
        }
        if (shouldExpandGroup) expandGroup(groupPosition);
        setSelection(getFlatListPosition(getPackedPositionForChild(
                groupPosition, childPosition)));
        return true;
    }

    public void setSelectedGroup(int groupPosition) {
        setSelection(getFlatListPosition(getPackedPositionForGroup(groupPosition)));
    }

    public long getSelectedPosition() {
        return getExpandableListPosition(getSelectedItemPosition());
    }

    public long getSelectedId() {
        long packed = getSelectedPosition();
        if (expandableAdapter == null) return -1;
        int group = getPackedPositionGroup(packed);
        int child = getPackedPositionChild(packed);
        return child < 0 ? expandableAdapter.getGroupId(group)
                : expandableAdapter.getChildId(group, child);
    }

    @Override
    public boolean onHostItemClick(int flatPosition, long id) {
        if (flatPosition < 0 || flatPosition >= flatGroups.size()) return false;
        int group = flatGroups.get(flatPosition);
        int child = flatChildren.get(flatPosition);
        View row = flatPosition < getChildCount() ? getChildAt(flatPosition) : null;
        if (child < 0) {
            if (groupClickListener != null
                    && groupClickListener.onGroupClick(this, row, group,
                            expandableAdapter.getGroupId(group))) {
                return true;
            }
            if (isGroupExpanded(group)) collapseGroup(group);
            else expandGroup(group);
            return true;
        }
        if (childClickListener != null && expandableAdapter.isChildSelectable(group, child)) {
            return childClickListener.onChildClick(this, row, group, child,
                    expandableAdapter.getChildId(group, child));
        }
        return super.onHostItemClick(flatPosition, id);
    }

    public void setChildDivider(android.graphics.drawable.Drawable divider) {
    }

    public void setChildIndicator(android.graphics.drawable.Drawable indicator) {
    }

    public void setChildIndicatorBounds(int left, int right) {
    }

    public void setChildIndicatorBoundsRelative(int start, int end) {
    }

    public void setGroupIndicator(android.graphics.drawable.Drawable indicator) {
    }

    public void setIndicatorBounds(int left, int right) {
    }

    public void setIndicatorBoundsRelative(int start, int end) {
    }

    private void rebuild() {
        rebuildFlatRows();
        if (expandableAdapter != null) {
            // The VM ListView materializes rows during setAdapter(), and unlike
            // the platform Recycler it does not observe DataSetObservable.
            // Rebinding forces the guest tree to rebuild after expand/collapse.
            super.setAdapter(flatAdapter);
        }
    }

    private void rebuildFlatRows() {
        if (expandableAdapter == null) {
            flatGroups.clear();
            flatChildren.clear();
            return;
        }
        flatGroups.clear();
        flatChildren.clear();
        for (int group = 0; group < expandableAdapter.getGroupCount(); group++) {
            flatGroups.add(group);
            flatChildren.add(-1);
            if (!isGroupExpanded(group)) continue;
            int count = expandableAdapter.getChildrenCount(group);
            for (int child = 0; child < count; child++) {
                flatGroups.add(group);
                flatChildren.add(child);
            }
        }
    }

    private final class FlatAdapter extends BaseAdapter {
        public int getCount() {
            return flatGroups.size();
        }

        public Object getItem(int position) {
            int group = flatGroups.get(position);
            int child = flatChildren.get(position);
            return child < 0 ? expandableAdapter.getGroup(group)
                    : expandableAdapter.getChild(group, child);
        }

        public long getItemId(int position) {
            int group = flatGroups.get(position);
            int child = flatChildren.get(position);
            return child < 0 ? expandableAdapter.getCombinedGroupId(
                    expandableAdapter.getGroupId(group))
                    : expandableAdapter.getCombinedChildId(
                            expandableAdapter.getGroupId(group),
                            expandableAdapter.getChildId(group, child));
        }

        public View getView(int position, View convertView, ViewGroup parent) {
            int group = flatGroups.get(position);
            int child = flatChildren.get(position);
            if (child < 0) {
                return expandableAdapter.getGroupView(
                        group, isGroupExpanded(group), convertView, parent);
            }
            return expandableAdapter.getChildView(
                    group, child,
                    child == expandableAdapter.getChildrenCount(group) - 1,
                    convertView, parent);
        }
    }
}
