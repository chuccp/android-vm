package android.database;

import java.util.ArrayList;

public class DataSetObservable {
    protected final ArrayList<DataSetObserver> mObservers = new ArrayList<>();
    public void registerObserver(DataSetObserver observer) { if (observer != null) mObservers.add(observer); }
    public void unregisterObserver(DataSetObserver observer) { mObservers.remove(observer); }
    public void unregisterAll() { mObservers.clear(); }
    public void notifyChanged() {
        for (int i = mObservers.size() - 1; i >= 0; i--) mObservers.get(i).onChanged();
    }
    public void notifyInvalidated() {
        for (int i = mObservers.size() - 1; i >= 0; i--) mObservers.get(i).onInvalidated();
    }
}
