package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.Spinner（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class Spinner extends AdapterView<SpinnerAdapter> {

    public Spinner(Context context) {
        super(context);
        applyDefaultSpinnerMetrics(context);
        ensureArrow();
    }

    public Spinner(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultSpinnerMetrics(context);
        ensureArrow();
    }

    public Spinner(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultSpinnerMetrics(context);
        ensureArrow();
    }

    public Spinner(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultSpinnerMetrics(context);
        ensureArrow();
    }

    /**
     * Widget.Material.Spinner 默认背景 btn_dropdown 的箭头区留白：
     * 选中项右侧保留 48dp 给下拉指示器。XML 显式 padding 会在 inflate 阶段
     * 覆盖这里的默认值。
     */
    private void applyDefaultSpinnerMetrics(Context context) {
        float density = 3f;
        if (context != null && context.getResources() != null) {
            float d = context.getResources().getDisplayMetrics().density;
            if (d > 0f) density = d;
        }
        setPadding(getPaddingLeft(), getPaddingTop(),
                Math.round(48f * density), getPaddingBottom());
        setClickable(true);
    }

    private void ensureArrow() {
        if (mArrow == null) {
            mArrow = new SpinnerArrow(getContext());
            addView(mArrow);
        }
    }

    private android.view.View mArrow;

    private android.widget.SpinnerAdapter mAdapter;

    public <T extends android.widget.SpinnerAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        // AOSP 同形：Spinner 只显示当前选中项，没有条目视图就只剩空白。
        removeAllViews();
        mArrow = null;
        if (adapter != null && adapter.getCount() > 0) {
            android.view.View child = adapter.getView(0, null, this);
            if (child != null) addView(child);
        }
        ensureArrow();
        requestLayout();
        invalidate();
    }

    public android.widget.SpinnerAdapter getAdapter() {
        return mAdapter;
    }

    private float density() {
        float d = 3f;
        if (getContext() != null && getContext().getResources() != null) {
            float v = getContext().getResources().getDisplayMetrics().density;
            if (v > 0f) d = v;
        }
        return d;
    }

    /**
     * Widget.Material.Spinner 背景 LayerDrawable 的固有尺寸为 48dp x 24dp
     * （箭头层 24dp，右侧 paddingEnd 48dp）。未设置 adapter 时按该固有尺寸
     * 测量；有选中项时按选中项尺寸与固有尺寸取大。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        float d = density();
        int desiredWidth = Math.round(48f * d);
        int desiredHeight = Math.round(24f * d);
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child == mArrow) continue;
            measureChild(child, widthMeasureSpec, heightMeasureSpec);
            int cw = child.getMeasuredWidth() + getPaddingLeft() + getPaddingRight();
            int ch = child.getMeasuredHeight() + getPaddingTop() + getPaddingBottom();
            if (cw > desiredWidth) desiredWidth = cw;
            if (ch > desiredHeight) desiredHeight = ch;
        }
        int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int width = widthMode == MeasureSpec.EXACTLY ? widthSize
                : (widthMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredWidth, widthSize) : desiredWidth);
        int height = heightMode == MeasureSpec.EXACTLY ? heightSize
                : (heightMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredHeight, heightSize) : desiredHeight);
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        super.onLayout(changed, left, top, right, bottom);
        if (mArrow == null || getWidth() <= 0 || getHeight() <= 0) return;
        float d = 3f;
        if (getContext() != null && getContext().getResources() != null) {
            float v = getContext().getResources().getDisplayMetrics().density;
            if (v > 0f) d = v;
        }
        final int arrowW = Math.max(1, Math.round(10f * d));
        final int arrowH = Math.max(1, Math.round(5.2f * d));
        final int x = getWidth() - Math.round(19f * d) - arrowW;
        final int y = Math.round((getHeight() - arrowH) * 0.5f) + 1;
        mArrow.layout(x, y, x + arrowW, y + arrowH);
    }

    public void setSelection(int position) {
    }

    public int getSelectedItemPosition() {
        return 0;
    }

    public Object getSelectedItem() {
        return null;
    }

    public void setOnItemSelectedListener(AdapterView.OnItemSelectedListener listener) {
        super.setOnItemSelectedListener(listener);
    }
}
