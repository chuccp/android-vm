package android.widget;

import android.database.DataSetObserver;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;

/** Guest 侧 android.widget.BaseAdapter（lib owner，最小面）。 */
public abstract class BaseAdapter implements ListAdapter, SpinnerAdapter {

    private final ArrayList<DataSetObserver> mObservers = new ArrayList<>();

    @Override
    public boolean hasStableIds() {
        return false;
    }

    @Override
    public int getViewTypeCount() {
        return 1;
    }

    @Override
    public int getItemViewType(int position) {
        return 0;
    }

    @Override
    public boolean isEmpty() {
        return getCount() == 0;
    }

    @Override
    public boolean areAllItemsEnabled() {
        return true;
    }

    @Override
    public boolean isEnabled(int position) {
        return true;
    }

    @Override
    public void registerDataSetObserver(DataSetObserver observer) {
        if (observer != null && !mObservers.contains(observer)) mObservers.add(observer);
    }

    @Override
    public void unregisterDataSetObserver(DataSetObserver observer) {
        mObservers.remove(observer);
    }

    public void notifyDataSetChanged() {
        if (mObservers.isEmpty()) return;
        ArrayList<DataSetObserver> copy = new ArrayList<>(mObservers);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onChanged();
        }
    }

    public void notifyDataSetInvalidated() {
        if (mObservers.isEmpty()) return;
        ArrayList<DataSetObserver> copy = new ArrayList<>(mObservers);
        for (int i = 0; i < copy.size(); i++) {
            copy.get(i).onInvalidated();
        }
    }
}
