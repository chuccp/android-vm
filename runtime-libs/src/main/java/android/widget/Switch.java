package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/** Two-state switch backed by the guest widget state. */
public class Switch extends CompoundButton {
    public Switch(Context context) {
        super(context);
        VmWidgets.initSwitch(this);
    }

    public Switch(Context context, AttributeSet attrs) {
        this(context);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }
}
