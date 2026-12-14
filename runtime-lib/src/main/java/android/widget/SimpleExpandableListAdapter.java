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
 *
 * <p>行样式按 {@code android.R.layout.simple_expandable_list_item_1} 的口径补齐
 * （guest 没有框架布局资源）：直装实测组行/子行都是 192px（64dp）高、文本 16sp、
 * 颜色 #202020、左内距 40dp、垂直居中；此前是默认 14sp / 无内距 / 57px 高，
 * 与直装完全对不上。
 */
public class SimpleExpandableListAdapter extends BaseExpandableListAdapter {

    private final Context mContext;
    private final List<? extends Map<String, ?>> mGroupData;
    private final List<? extends List<? extends Map<String, ?>>> mChildData;
    private final String[] mGroupFrom;
    private final String[] mChildFrom;
    private final int mGroupLayout;
    private final int mChildLayout;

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
        mGroupLayout = groupLayout;
        mChildLayout = childLayout;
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
        if (!(convertView instanceof TextView)) applyRowStyle(view, mGroupLayout);
        view.setText(firstValue(getGroup(groupPosition), mGroupFrom));
        return view;
    }

    @Override
    public View getChildView(int groupPosition, int childPosition, boolean isLastChild,
                             View convertView, ViewGroup parent) {
        TextView view = convertView instanceof TextView
                ? (TextView) convertView : new TextView(mContext);
        if (!(convertView instanceof TextView)) applyRowStyle(view, mChildLayout);
        view.setText(firstValue(getChild(groupPosition, childPosition), mChildFrom));
        return view;
    }

    /**
     * 按框架行布局补样式：simple_expandable_list_item_1/2 → 16sp / #202020 /
     * 左内距 40dp / 最小高度 64dp / 垂直居中（直装实测）。
     *
     * <p>guest 没有框架布局资源，行只能自己造 TextView，因此不按布局 id 分支
     * （可展开列表的行布局只有这两个口径）。
     */
    private void applyRowStyle(TextView view, int layout) {
        final float density = density();
        view.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 16f);
        view.setTextColor(0xFF202020);
        final int horizontal = Math.round(40f * density);
        view.setPadding(horizontal, 0, horizontal, 0);
        view.setMinimumHeight(Math.round(64f * density));
        view.setGravity(android.view.Gravity.CENTER_VERTICAL);
    }

    private float density() {
        if (mContext != null && mContext.getResources() != null) {
            float density = mContext.getResources().getDisplayMetrics().density;
            if (density > 0f) return density;
        }
        return 3.0f;
    }

    private static CharSequence firstValue(Object row, String[] keys) {
        if (!(row instanceof Map) || keys == null || keys.length == 0) return "";
        Object value = ((Map<?, ?>) row).get(keys[0]);
        return value == null ? "" : String.valueOf(value);
    }
}
