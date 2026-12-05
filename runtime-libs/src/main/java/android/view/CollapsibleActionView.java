package android.view;

/** Action view that can expand inside and collapse back to an action bar. */
public interface CollapsibleActionView {
    void onActionViewCollapsed();
    void onActionViewExpanded();
}
