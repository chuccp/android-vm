package android.widget;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Guest 侧 android.widget.ArrayAdapter（lib owner）。
 *
 * <p>最小可用实现：保存数据集合，getView 自行建一个 TextView 显示 toString。
 * 不依赖 android.R.layout 资源（lib 的 R 只有 attr 子集）。
 */
public class ArrayAdapter<T> extends BaseAdapter {

    private final Context mContext;
    private final List<T> mItems;
    private final int mResource;

    public ArrayAdapter(Context context, int resource) {
        mContext = context;
        mResource = resource;
        mItems = new ArrayList<>();
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId) {
        this(context, resource);
    }

    public ArrayAdapter(Context context, int resource, T[] objects) {
        this(context, resource);
        if (objects != null) mItems.addAll(Arrays.asList(objects));
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId, T[] objects) {
        this(context, resource, objects);
    }

    public ArrayAdapter(Context context, int resource, List<T> objects) {
        this(context, resource);
        if (objects != null) mItems.addAll(objects);
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId, List<T> objects) {
        this(context, resource, objects);
    }

    public void add(T object) {
        mItems.add(object);
    }

    public void addAll(java.util.Collection<? extends T> collection) {
        mItems.addAll(collection);
    }

    public void addAll(T... items) {
        if (items != null) mItems.addAll(Arrays.asList(items));
    }

    public void insert(T object, int index) {
        mItems.add(index, object);
    }

    public void remove(T object) {
        mItems.remove(object);
    }

    public void clear() {
        mItems.clear();
    }

    public Context getContext() {
        return mContext;
    }

    /** AOSP 同形：下拉项布局资源（悬浮弹层由宿主/渲染面承接）。 */
    public void setDropDownViewResource(int resource) {
    }

    public void setNotifyOnChange(boolean notifyOnChange) {
    }

    public int getPosition(T item) {
        return mItems.indexOf(item);
    }

    public void sort(java.util.Comparator<? super T> comparator) {
        if (comparator != null) java.util.Collections.sort(mItems, comparator);
    }

    @Override
    public int getCount() {
        return mItems.size();
    }

    @Override
    public T getItem(int position) {
        return position >= 0 && position < mItems.size() ? mItems.get(position) : null;
    }

    @Override
    public long getItemId(int position) {
        return position;
    }

    @Override
    public View getView(int position, View convertView, ViewGroup parent) {
        TextView view = convertView instanceof TextView
                ? (TextView) convertView : new TextView(mContext);
        if (!(convertView instanceof TextView)) applyRowStyle(view, parent);
        T item = getItem(position);
        view.setText(item == null ? "" : item.toString());
        return view;
    }

    /**
     * 按 {@code android.R.layout.simple_list_item_1} 的口径给新建的行视图补样式。
     *
     * <p>guest 没有框架布局资源，适配器只能自己造 TextView；不补样式时行只有
     * 默认 14sp / 主题默认色 / 无内距。直装实测（StackView 子项 259×144）：
     * 文本 16sp、颜色 #202020、左右内距 16dp、最小高度 48dp、垂直居中。
     *
     * <p>只在 StackView 下生效：其它容器（Spinner 下拉、GridView 等）用的是
     * 各自的框架行布局，口径不同，本轮不动。
     */
    private void applyRowStyle(TextView view, ViewGroup parent) {
        if (!(parent instanceof StackView)) return;
        final float density = density();
        view.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 16f);
        view.setTextColor(0xFF202020);
        final int horizontal = Math.round(16f * density);
        view.setPadding(horizontal, 0, horizontal, 0);
        view.setMinimumHeight(Math.round(48f * density));
        view.setGravity(android.view.Gravity.CENTER_VERTICAL);
    }

    private float density() {
        if (mContext != null && mContext.getResources() != null) {
            float density = mContext.getResources().getDisplayMetrics().density;
            if (density > 0f) return density;
        }
        return 3.0f;
    }

    @Override
    public View getDropDownView(int position, View convertView, ViewGroup parent) {
        return getView(position, convertView, parent);
    }
}
