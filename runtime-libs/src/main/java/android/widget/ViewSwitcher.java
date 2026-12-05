package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

/** Base class for two-child animated view switchers. */
public class ViewSwitcher extends ViewAnimator {
    private ViewSwitcher$ViewFactory factory;
    private boolean animateFirstView = true;

    public ViewSwitcher(Context context) {
        super(context);
    }

    public ViewSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public void setFactory(ViewSwitcher$ViewFactory factory) {
        this.factory = factory;
        removeAllViews();
        if (factory != null) {
            addView(factory.makeView());
            addView(factory.makeView());
            setDisplayedChild(0);
        }
    }

    public ViewSwitcher$ViewFactory getFactory() {
        return factory;
    }

    public boolean getAnimateFirstView() {
        return animateFirstView;
    }

    public void setAnimateFirstView(boolean animate) {
        animateFirstView = animate;
    }

    @Override
    public void showNext() {
        super.showNext();
    }

    @Override
    public void showPrevious() {
        super.showPrevious();
    }
}
