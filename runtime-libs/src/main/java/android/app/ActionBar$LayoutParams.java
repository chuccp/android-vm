package android.app;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

public class ActionBar$LayoutParams extends ViewGroup.MarginLayoutParams {
    public int gravity;
    public ActionBar$LayoutParams(int width, int height) {
        super(width, height);
    }
    public ActionBar$LayoutParams(int width, int height, int gravity) {
        super(width, height);
        this.gravity = gravity;
    }
    public ActionBar$LayoutParams(int gravity) {
        this(MATCH_PARENT, MATCH_PARENT, gravity);
    }
    public ActionBar$LayoutParams(Context context, AttributeSet attrs) {
        this(0, 0);
    }
    public ActionBar$LayoutParams(ViewGroup.LayoutParams source) {
        super(source);
    }
    public ActionBar$LayoutParams(ActionBar$LayoutParams source) {
        super(source);
        gravity = source.gravity;
    }
}
