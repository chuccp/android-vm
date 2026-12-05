package android.widget;

import android.view.ContextMenu;
import android.view.View;

public class AdapterView$AdapterContextMenuInfo
        implements ContextMenu.ContextMenuInfo {
    public long id;
    public int position;
    public View targetView;
    public AdapterView$AdapterContextMenuInfo(View targetView, int position, long id) {
        this.targetView = targetView;
        this.position = position;
        this.id = id;
    }
}
