package android.widget;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

import java.util.List;
import java.util.Map;

/** Map-backed expandable adapter that renders groups and children as TextViews. */
public class SimpleExpandableListAdapter extends BaseExpandableListAdapter {
    private final Context context;
    private final List<? extends Map<String, ?>> groups;
    private final int groupFromIndex;
    private final int childFromIndex;
    private final List<? extends List<? extends Map<String, ?>>> children;

    public SimpleExpandableListAdapter(
            Context context,
            List<? extends Map<String, ?>> groupData, int groupLayout,
            String[] groupFrom, int[] groupTo,
            List<? extends List<? extends Map<String, ?>>> childData,
            int childLayout,
            String[] childFrom, int[] childTo) {
        this.context = context;
        this.groups = groupData;
        this.children = childData;
        this.groupFromIndex = findColumn(groupData, groupFrom);
        this.childFromIndex = findChildColumn(childData, childFrom);
    }

    public SimpleExpandableListAdapter(
            Context context,
            List<? extends Map<String, ?>> groupData, int expandedGroupLayout,
            int collapsedGroupLayout, String[] groupFrom, int[] groupTo,
            List<? extends List<? extends Map<String, ?>>> childData,
            int childLayout,
            String[] childFrom, int[] childTo) {
        this(context, groupData, expandedGroupLayout, groupFrom, groupTo,
                childData, childLayout, childFrom, childTo);
    }

    public SimpleExpandableListAdapter(
            Context context,
            List<? extends Map<String, ?>> groupData, int expandedGroupLayout,
            int collapsedGroupLayout, String[] groupFrom, int[] groupTo,
            List<? extends List<? extends Map<String, ?>>> childData,
            int childLayout, int lastChildLayout,
            String[] childFrom, int[] childTo) {
        this(context, groupData, expandedGroupLayout, groupFrom, groupTo,
                childData, childLayout, childFrom, childTo);
    }

    public int getGroupCount() {
        return groups.size();
    }

    public int getChildrenCount(int groupPosition) {
        return groupPosition >= 0 && groupPosition < children.size()
                ? children.get(groupPosition).size() : 0;
    }

    public Object getGroup(int groupPosition) {
        return groups.get(groupPosition);
    }

    public Object getChild(int groupPosition, int childPosition) {
        return children.get(groupPosition).get(childPosition);
    }

    public long getGroupId(int groupPosition) {
        return groupPosition;
    }

    public long getChildId(int groupPosition, int childPosition) {
        return childPosition;
    }

    public boolean hasStableIds() {
        return false;
    }

    public View getGroupView(int groupPosition, boolean isExpanded,
                             View convertView, ViewGroup parent) {
        return textView(convertView, groups.get(groupPosition), groupFromIndex,
                isExpanded ? "\u25BE " : "\u25B8 ");
    }

    public View getChildView(int groupPosition, int childPosition,
                             boolean isLastChild, View convertView, ViewGroup parent) {
        return textView(convertView,
                children.get(groupPosition).get(childPosition), childFromIndex, "    ");
    }

    public boolean isChildSelectable(int groupPosition, int childPosition) {
        return true;
    }

    private TextView textView(View convertView, Map<String, ?> data, int index,
                              String prefix) {
        TextView view = convertView instanceof TextView
                ? (TextView) convertView : new TextView(context);
        Object[] values = data.values().toArray();
        Object value = index >= 0 && index < values.length ? values[index] : null;
        view.setText(prefix + (value == null ? "" : value.toString()));
        view.setPadding(24, 20, 24, 20);
        return view;
    }

    private static int findColumn(List<? extends Map<String, ?>> rows, String[] from) {
        return from == null || from.length == 0 || rows.isEmpty() ? -1
                : new java.util.ArrayList<String>(rows.get(0).keySet()).indexOf(from[0]);
    }

    private static int findChildColumn(
            List<? extends List<? extends Map<String, ?>>> groups, String[] from) {
        for (List<? extends Map<String, ?>> rows : groups) {
            if (!rows.isEmpty()) return findColumn(rows, from);
        }
        return -1;
    }

}
