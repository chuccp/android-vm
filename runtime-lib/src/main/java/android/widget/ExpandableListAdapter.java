package android.widget;

import android.database.DataSetObserver;
import android.view.View;
import android.view.ViewGroup;

/** Guest 侧 android.widget.ExpandableListAdapter（lib owner，最小面）。 */
public interface ExpandableListAdapter {

    void registerDataSetObserver(DataSetObserver observer);

    void unregisterDataSetObserver(DataSetObserver observer);

    int getGroupCount();

    int getChildrenCount(int groupPosition);

    Object getGroup(int groupPosition);

    Object getChild(int groupPosition, int childPosition);

    long getGroupId(int groupPosition);

    long getChildId(int groupPosition, int childPosition);

    boolean hasStableIds();

    View getGroupView(int groupPosition, boolean isExpanded, View convertView,
                      ViewGroup parent);

    View getChildView(int groupPosition, int childPosition, boolean isLastChild,
                      View convertView, ViewGroup parent);

    boolean isChildSelectable(int groupPosition, int childPosition);

    boolean isEmpty();
}
