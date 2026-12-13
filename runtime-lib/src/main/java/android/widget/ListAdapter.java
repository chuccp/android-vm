package android.widget;

/** Guest 侧 android.widget.ListAdapter（lib owner）。 */
public interface ListAdapter extends Adapter {

    boolean areAllItemsEnabled();

    boolean isEnabled(int position);
}
