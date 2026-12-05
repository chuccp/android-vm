package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/** Two-child TextView switcher with AOSP text update semantics. */
public class TextSwitcher extends ViewSwitcher {
    public TextSwitcher(Context context) {
        super(context);
    }

    public TextSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    @Override
    public void setFactory(ViewSwitcher$ViewFactory factory) {
        super.setFactory(factory);
    }

    public void setCurrentText(CharSequence text) {
        TextView current = (TextView) getCurrentView();
        if (current != null) current.setText(text);
    }

    public void setText(CharSequence text) {
        int next = getDisplayedChild() == 0 ? 1 : 0;
        TextView child = (TextView) getChildAt(next);
        if (child != null) child.setText(text);
        setDisplayedChild(next);
    }

    public CharSequence getText() {
        TextView current = (TextView) getCurrentView();
        return current != null ? current.getText() : null;
    }
}
