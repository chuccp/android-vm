package android.widget;

/** List adapter that wraps another adapter. */
public interface WrapperListAdapter extends ListAdapter {
    ListAdapter getWrappedAdapter();
}
