package android.widget;

import android.content.Context;
import android.content.res.Resources;
import android.net.Uri;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/** List adapter for map-backed rows with filtering and ViewBinder support. */
public class SimpleAdapter extends BaseAdapter
        implements Filterable, ThemedSpinnerAdapter {
    public interface ViewBinder {
        boolean setViewValue(View view, Object data, String textRepresentation);
    }

    private final Context mContext;
    private final List<? extends Map<String, ?>> mData;
    private final int mResource;
    private final String[] mFrom;
    private final int[] mTo;
    private int mDropDownResource;
    private ViewBinder mViewBinder;
    private List<? extends Map<String, ?>> mFilteredData;
    private Filter mFilter;
    private Resources.Theme mDropDownTheme;

    public SimpleAdapter(Context context, List<? extends Map<String, ?>> data,
                         int resource, String[] from, int[] to) {
        mContext = context;
        mData = data;
        mFilteredData = data;
        mResource = mDropDownResource = resource;
        mFrom = from;
        mTo = to;
    }

    public int getCount() { return mFilteredData == null ? 0 : mFilteredData.size(); }
    public Object getItem(int position) {
        return mFilteredData == null || position < 0 || position >= mFilteredData.size()
                ? null : mFilteredData.get(position);
    }
    public long getItemId(int position) { return position; }

    public View getView(int position, View convertView, ViewGroup parent) {
        return createViewFromResource(position, convertView, parent, mResource);
    }

    public View getDropDownView(int position, View convertView, ViewGroup parent) {
        return createViewFromResource(position, convertView, parent, mDropDownResource);
    }

    private View createViewFromResource(int position, View convertView,
                                       ViewGroup parent, int resource) {
        View view = convertView;
        if (view == null) view = LayoutInflater.from(mContext).inflate(resource, parent, false);
        Map<String, ?> item = mFilteredData.get(position);
        for (int i = 0; i < mTo.length; i++) {
            View child = view.findViewById(mTo[i]);
            if (child == null) continue;
            Object data = item.get(mFrom[i]);
            String text = data == null ? "" : data.toString();
            if (mViewBinder != null && mViewBinder.setViewValue(child, data, text)) continue;
            if (child instanceof TextView) setViewText((TextView) child, text);
            else if (child instanceof ImageView) {
                if (data instanceof Integer) setViewImage((ImageView) child, (Integer) data);
                else if (data instanceof android.graphics.Bitmap) {
                    ((ImageView) child).setImageBitmap((android.graphics.Bitmap) data);
                } else setViewImage((ImageView) child, text);
            }
        }
        return view;
    }

    public void setViewImage(ImageView v, int value) { v.setImageResource(value); }
    public void setViewImage(ImageView v, String value) {
        if (value == null) v.setImageDrawable(null);
        else {
            try { v.setImageResource(Integer.parseInt(value)); }
            catch (NumberFormatException ignored) { v.setImageURI(Uri.parse(value)); }
        }
    }
    public void setViewText(TextView v, String text) { v.setText(text); }
    public ViewBinder getViewBinder() { return mViewBinder; }
    public void setViewBinder(ViewBinder binder) { mViewBinder = binder; }
    public void setDropDownViewResource(int resource) { mDropDownResource = resource; }
    public Resources.Theme getDropDownViewTheme() { return mDropDownTheme; }
    public void setDropDownViewTheme(Resources.Theme theme) { mDropDownTheme = theme; }

    public Filter getFilter() {
        if (mFilter == null) {
            mFilter = new Filter() {
                @Override protected FilterResults performFiltering(CharSequence prefix) {
                    FilterResults results = new FilterResults();
                    if (prefix == null || prefix.length() == 0) {
                        results.values = mData;
                        results.count = mData == null ? 0 : mData.size();
                        return results;
                    }
                    String needle = prefix.toString().toLowerCase();
                    ArrayList<Map<String, ?>> matches = new ArrayList<>();
                    if (mData != null) {
                        for (Map<String, ?> item : mData) {
                            for (String key : mFrom) {
                                Object value = item.get(key);
                                if (value != null && value.toString().toLowerCase().contains(needle)) {
                                    matches.add(item);
                                    break;
                                }
                            }
                        }
                    }
                    results.values = matches;
                    results.count = matches.size();
                    return results;
                }
                @SuppressWarnings("unchecked")
                @Override protected void publishResults(CharSequence constraint,
                                                       FilterResults results) {
                    mFilteredData = (List<? extends Map<String, ?>>) results.values;
                    if (results.count > 0) notifyDataSetChanged();
                    else notifyDataSetInvalidated();
                }
            };
        }
        return mFilter;
    }
}
