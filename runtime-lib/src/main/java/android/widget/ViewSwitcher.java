package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.ViewSwitcher（AOSP 语义）。
 *
 * <p>通过 {@link ViewFactory} 预创建两个可切换子视图，{@link #getNextView()}
 * 返回下一次将要显示的视图；{@link ImageSwitcher} 等子类依赖该契约。
 */
public class ViewSwitcher extends ViewAnimator {

    private ViewFactory mFactory;

    public ViewSwitcher(Context context) {
        super(context);
    }

    public ViewSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewSwitcher(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewSwitcher(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setFactory(ViewFactory factory) {
        mFactory = factory;
        if (factory == null) return;
        while (getChildCount() < 2) {
            View child = factory.makeView();
            if (child == null) break;
            super.addView(child, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
        }
    }

    public ViewFactory getFactory() {
        return mFactory;
    }

    @Override
    public void addView(View child, int index, ViewGroup.LayoutParams params) {
        if (getChildCount() >= 2) {
            throw new IllegalStateException("ViewSwitcher can only have 2 children");
        }
        super.addView(child, index, params);
    }

    public View getNextView() {
        int which = getDisplayedChild() == 0 ? 1 : 0;
        return getChildAt(which);
    }

    public void reset() {
        removeAllViews();
    }

    @Override
    public CharSequence getAccessibilityClassName() {
        return ViewSwitcher.class.getName();
    }

    public interface ViewFactory {
        default View makeView() {
            return null;
        }
    }
}
