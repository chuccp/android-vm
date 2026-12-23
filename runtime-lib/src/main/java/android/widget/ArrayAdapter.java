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
    private int mFieldId;
    private int mDropDownResource;
    private android.view.LayoutInflater mInflater;

    public ArrayAdapter(Context context, int resource) {
        mContext = context;
        mResource = resource;
        mDropDownResource = resource;
        mItems = new ArrayList<>();
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId) {
        this(context, resource);
        mFieldId = textViewResourceId;
    }

    public ArrayAdapter(Context context, int resource, T[] objects) {
        this(context, resource);
        if (objects != null) mItems.addAll(Arrays.asList(objects));
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId, T[] objects) {
        this(context, resource, textViewResourceId);
        if (objects != null) mItems.addAll(Arrays.asList(objects));
    }

    public ArrayAdapter(Context context, int resource, List<T> objects) {
        this(context, resource);
        if (objects != null) mItems.addAll(objects);
    }

    public ArrayAdapter(Context context, int resource, int textViewResourceId, List<T> objects) {
        this(context, resource, textViewResourceId);
        if (objects != null) mItems.addAll(objects);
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

    /** AOSP 同形：下拉项布局资源。 */
    public void setDropDownViewResource(int resource) {
        mDropDownResource = resource;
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
        return createViewFromResource(mResource, position, convertView, parent);
    }

    /**
     * AOSP ArrayAdapter 口径：优先按构造传入的 item 布局资源 inflate，
     * 资源不可用（例如框架内建的 android.R.layout.simple_list_item_1 在 VM
     * 资源表里没有实体条目）时才回退到等价的 simple_list_item_1 TextView。
     */
    private View createViewFromResource(int resource, int position, View convertView,
                                        ViewGroup parent) {
        View view = convertView;
        TextView textView = null;
        if (view == null) {
            view = inflateResource(resource, parent);
        }
        if (view != null) {
            if (mFieldId == 0) {
                if (view instanceof TextView) textView = (TextView) view;
            } else {
                View found = view.findViewById(mFieldId);
                if (found instanceof TextView) textView = (TextView) found;
            }
        }
        if (view == null || textView == null) {
            if (mFieldId == 0) {
                textView = view instanceof TextView ? (TextView) view : new TextView(mContext);
                view = textView;
                if (convertView == null) applyRowStyle(textView, parent);
            } else {
                // 指定了 textViewResourceId 但 item 根布局没有该 TextView：
                // 与 AOSP 一样在运行期暴露布局错误，而不是静默显示空白行。
                throw new IllegalStateException("ArrayAdapter requires a TextView with id "
                        + mFieldId + " in resource " + resource);
            }
        }
        T item = getItem(position);
        textView.setText(item == null ? "" : item.toString());
        return view;
    }

    private View inflateResource(int resource, ViewGroup parent) {
        if (resource == 0 || mContext == null) return null;
        if (mInflater == null) {
            mInflater = android.view.LayoutInflater.from(mContext);
        }
        try {
            return mInflater.inflate(resource, parent, false);
        } catch (RuntimeException missingResourceFallback) {
            return null;
        }
    }

    /**
     * 按 {@code android.R.layout.simple_list_item_1} 的口径给回退行视图补样式：
     * 文本 16sp、颜色 #202020、左右内距 16dp、最小高度 48dp、垂直居中。
     */
    private void applyRowStyle(TextView view, ViewGroup parent) {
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
        final int resource = mDropDownResource != 0 ? mDropDownResource : mResource;
        return createViewFromResource(resource, position, convertView, parent);
    }
}
