package android.widget;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.Menu;
import android.view.MenuItem;
import android.view.ViewGroup;

/** Horizontal action-menu host with overflow state and menu-item dispatch. */
public class ActionMenuView extends LinearLayout {
    public interface OnMenuItemClickListener {
        boolean onMenuItemClick(MenuItem item);
    }

    public static class LayoutParams extends LinearLayout.LayoutParams {
        public LayoutParams(Context c, AttributeSet attrs) { super(c, attrs); }
        public LayoutParams(ViewGroup.LayoutParams other) { super(other); }
        public LayoutParams(LayoutParams other) { super(other); }
        public LayoutParams(int width, int height) { super(width, height); }
    }

    private Menu mMenu;
    private Drawable mOverflowIcon;
    private int mPopupTheme;
    private boolean mOverflowMenuShowing;
    private OnMenuItemClickListener mOnMenuItemClickListener;

    public ActionMenuView(Context context) { super(context); init(); }
    public ActionMenuView(Context context, AttributeSet attrs) { super(context, attrs); init(); }

    private void init() {
        setOrientation(HORIZONTAL);
        setGravity(android.view.Gravity.CENTER_VERTICAL);
    }

    public Menu getMenu() { return mMenu; }
    public void setMenu(Menu menu) { mMenu = menu; requestLayout(); invalidate(); }
    public void setOverflowIcon(Drawable icon) {
        mOverflowIcon = icon;
        invalidate();
    }
    public Drawable getOverflowIcon() { return mOverflowIcon; }
    public void setPopupTheme(int resId) { mPopupTheme = resId; }
    public int getPopupTheme() { return mPopupTheme; }

    public void setOnMenuItemClickListener(OnMenuItemClickListener listener) {
        mOnMenuItemClickListener = listener;
    }

    public boolean showOverflowMenu() {
        if (mMenu == null || mMenu.size() == 0) return false;
        mOverflowMenuShowing = true;
        invalidate();
        return true;
    }

    public boolean hideOverflowMenu() {
        if (!mOverflowMenuShowing) return false;
        mOverflowMenuShowing = false;
        invalidate();
        return true;
    }

    public void dismissPopupMenus() { hideOverflowMenu(); }
    public boolean isOverflowMenuShowing() { return mOverflowMenuShowing; }

    public void onConfigurationChanged(Configuration newConfig) { requestLayout(); }

    @Override public void onDetachedFromWindow() {
        hideOverflowMenu();
        super.onDetachedFromWindow();
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        int width = MeasureSpec.getSize(widthSpec);
        int height = getSuggestedMinimumHeight();
        int childWidth = 0;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            child.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            childWidth = Math.max(childWidth, child.getMeasuredWidth());
            height = Math.max(height, child.getMeasuredHeight());
        }
        setMeasuredDimension(resolveSize(childWidth * Math.max(1, getChildCount()), widthSpec),
                resolveSize(height, heightSpec));
    }

    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int x = getPaddingLeft();
        int center = (b - t) / 2;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            int w = child.getMeasuredWidth();
            int h = child.getMeasuredHeight();
            child.layout(x, center - h / 2, x + w, center + h / 2);
            x += w;
        }
    }

    @Override protected LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    @Override protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) {
        return new LayoutParams(p);
    }

    @Override public LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    @Override protected boolean checkLayoutParams(ViewGroup.LayoutParams p) {
        return p instanceof LayoutParams;
    }
}
