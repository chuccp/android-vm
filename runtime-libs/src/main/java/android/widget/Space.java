package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

/** AOSP Space: an invisible View used to reserve layout space. */
public final class Space extends View {
    public Space(Context context) {
        super(context);
    }

    public Space(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public Space(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Space(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }
}
