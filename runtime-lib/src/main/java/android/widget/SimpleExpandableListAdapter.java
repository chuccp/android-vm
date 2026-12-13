package android.widget;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

import java.util.List;
import java.util.Map;

/**
 * Guest 侧 android.widget.SimpleExpandableListAdapter（lib owner，最小面）。
 *
 * <p>以 groupData/childData 的 Map 列表为数据源；视图用 TextView 显示映射值。
 * 真实布局资源由宿主渲染面承接，这里保证 inflate/构造链不断。
 */
public class SimpleExpandableListAdapter extends BaseExpandableListAdapter {

    private final Context mContext;
    private final List<? extends Map<String, ?>> mGroupData;
    private final List<? extends List<? extends Map<String, ?>>> mChildData;
    private final String[] mGroupFrom;
    private final String[] mChildFrom;

    public SimpleExpandableListAdapter(Context context,
                                       List<? extends Map<String, ?>> groupData,
                                       int groupLayout, String[] groupFrom, int[] groupTo,
                                       List<? extends List<? extends Map<String, ?>>> childData,
                                       int childLayout, String[] childFrom, int[] childTo) {
        mContext = context;
        mGroupData = groupData;
        mChildData = childData;
        mGroupFrom = groupFrom;
        mChildFrom = childFrom;
    }

    public SimpleExpandableListAdapter(Context context,
                                       List<? extends Map<String, ?>> groupData,
                                       int expandedGroupLayout, int collapsedGroupLayout,
                                       String[] groupFrom, int[] groupTo,
                                       List<? extends List<? extends Map<String, ?>>> childData,
                                       int childLayout, int lastChildLayout,
                                       String[] childFrom, int[] childTo) {
        this(context, groupData, expandedGroupLayout, groupFrom, groupTo, childData,
                childLayout, childFrom, childTo);
    }

    @Override
    public int getGroupCount() {
        return mGroupData == null ? 0 : mGroupData.size();
    }

    @Override
    public int getChildrenCount(int groupPosition) {
        if (mChildData == null || groupPosition < 0 || groupPosition >= mChildData.size()) {
            return 0;
        }
        List<? extends Map<String, ?>> children = mChildData.get(groupPosition);
        return children == null ? 0 : children.size();
    }

    @Override
    public Object getGroup(int groupPosition) {
        return mGroupData == null || groupPosition < 0 || groupPosition >= mGroupData.size()
                ? null : mGroupData.get(groupPosition);
    }

    @Override
    public Object getChild(int groupPosition, int childPosition) {
        if (mChildData == null || groupPosition < 0 || groupPosition >= mChildData.size()) {
            return null;
        }
        List<? extends Map<String, ?>> children = mChildData.get(groupPosition);
        if (children == null || childPosition < 0 || childPosition >= children.size()) return null;
        return children.get(childPosition);
    }

    @Override
    public View getGroupView(int groupPosition, boolean isExpanded, View convertView,
                             ViewGroup parent) {
        TextView view = convertView instanceof TextView
                ? (TextView) convertView : new TextView(mContext);
        view.setText(firstValue(getGroup(groupPosition), mGroupFrom));
        return view;
    }

    @Override
    public View getChildView(int groupPosition, int childPosition, boolean isLastChild,
                             View convertView, ViewGroup parent) {
        TextView view = convertView instanceof TextView
                ? (TextView) convertView : new TextView(mContext);
        view.setText(firstValue(getChild(groupPosition, childPosition), mChildFrom));
        return view;
    }

    private static CharSequence firstValue(Object row, String[] keys) {
        if (!(row instanceof Map) || keys == null || keys.length == 0) return "";
        Object value = ((Map<?, ?>) row).get(keys[0]);
        return value == null ? "" : String.valueOf(value);
    }
}
