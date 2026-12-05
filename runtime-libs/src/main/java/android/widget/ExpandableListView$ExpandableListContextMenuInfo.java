package android.widget;

import android.view.ContextMenu;
import android.view.View;

public class ExpandableListView$ExpandableListContextMenuInfo
        implements ContextMenu.ContextMenuInfo {
    public long packedPosition;
    public long id;
    public View targetView;
    public ExpandableListView$ExpandableListContextMenuInfo(
            View targetView, long packedPosition, long id) {
        this.targetView = targetView;
        this.packedPosition = packedPosition;
        this.id = id;
    }
}
