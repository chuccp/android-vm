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
        T item = getItem(position);
        view.setText(item == null ? "" : item.toString());
        return view;
    }

    @Override
    public View getDropDownView(int position, View convertView, ViewGroup parent) {
        return getView(position, convertView, parent);
    }
}
