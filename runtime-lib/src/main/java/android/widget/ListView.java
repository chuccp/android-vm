package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import java.util.ArrayList;
import java.util.List;
/**
 * Guest 侧 android.widget.ListView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ListView extends AdapterView<ListAdapter> {

    public ListView(Context context) {
        super(context);
    }

    public ListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private android.widget.ListAdapter mAdapter;
    private Context mContext;
    private final List<android.view.View> mRows = new ArrayList<>();
    private final List<android.view.View> mDividers = new ArrayList<>();

    /** AOSP 同形：数据适配器。 */
    public <T extends android.widget.ListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        mContext = getContext();
        rebuildItemViews();
    }

    /** AOSP 同形：适配器就位后逐条生成子视图并纵向堆叠（否则列表区恒空白）。 */
    private void rebuildItemViews() {
        removeAllViews();
        mRows.clear();
        mDividers.clear();
        if (mAdapter == null) return;
        final int count = mAdapter.getCount();
        int rowCount = 0;
        for (int i = 0; i < count; i++) {
            android.view.View child = mAdapter.getView(i, null, this);
            if (child != null) {
                mRows.add(child);
                addView(child);
                rowCount++;
            }
        }
        // ListView 默认 divider 作为真实子视图进入场景树：宿主将平台 ListView
        // 物化为容器，不采集其 onDraw，因此分隔线不能只画在 guest Canvas。
        for (int i = 0; i < rowCount - 1; i++) {
            android.view.View divider = new android.view.View(mContext);
            divider.setBackgroundColor(0xFFE0E0E0);
            mDividers.add(divider);
            addView(divider, new LayoutParams(LayoutParams.MATCH_PARENT, dividerHeight()));
        }
        requestLayout();
        invalidate();
    }

    private int dividerHeight() {
        return Math.max(1, Math.round(density() * 1f));
    }

    private float density() {
        if (getContext() != null && getContext().getResources() != null) {
            float d = getContext().getResources().getDisplayMetrics().density;
            if (d > 0f) return d;
        }
        return 3f;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        final int listPadH = getPaddingLeft() + getPaddingRight();
        final int listPadV = getPaddingTop() + getPaddingBottom();
        int total = listPadV;
        int dividerCount = 0;
        for (int i = 0; i < mRows.size(); i++) {
            android.view.View child = mRows.get(i);
            if (child == null || child.getVisibility() == GONE) continue;
            // AOSP AbsListView.measureScrapChild：子项按自身 LayoutParams 测量。
            android.view.ViewGroup.LayoutParams lp = child.getLayoutParams();
            final int cw = lp != null ? lp.width
                    : android.view.ViewGroup.LayoutParams.MATCH_PARENT;
            final int ch = lp != null ? lp.height
                    : android.view.ViewGroup.LayoutParams.WRAP_CONTENT;
            final int childWidthSpec = android.view.ViewGroup.getChildMeasureSpec(
                    widthMeasureSpec, listPadH, cw);
            final int childHeightSpec;
            if (ch > 0) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY);
            } else {
                childHeightSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            child.measure(childWidthSpec, childHeightSpec);
            total += child.getMeasuredHeight();
            if (i < mRows.size() - 1) {
                total += dividerHeight();
                dividerCount++;
            }
        }
        final int contentWidth = Math.max(0, widthSize - listPadH);
        for (int i = 0; i < mDividers.size(); i++) {
            android.view.View d = mDividers.get(i);
            if (d != null) {
                d.measure(MeasureSpec.makeMeasureSpec(contentWidth, MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec(dividerHeight(), MeasureSpec.EXACTLY));
            }
        }
        // AOSP：EXACTLY 必须吃满父给出的高度（列表固定 120dp 时不能按内容收缩）；
        // AT_MOST 取内容与上限较小值；UNSPECIFIED 用内容高度。
        int height;
        if (heightMode == MeasureSpec.EXACTLY) {
            height = heightSize;
        } else if (heightMode == MeasureSpec.AT_MOST) {
            height = Math.min(total, heightSize);
        } else {
            height = total;
        }
        setMeasuredDimension(widthSize, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int listWidth = Math.max(0, getMeasuredWidth() - padLeft - getPaddingRight());
        final int dividerHeight = dividerHeight();
        int y = padTop;
        for (int i = 0; i < mRows.size(); i++) {
            android.view.View child = mRows.get(i);
            if (child == null || child.getVisibility() == GONE) continue;
            final int h = child.getMeasuredHeight();
            child.layout(padLeft, y, padLeft + listWidth, y + h);
            y += h;
            if (i < mRows.size() - 1) {
                android.view.View divider = i < mDividers.size() ? mDividers.get(i) : null;
                if (divider != null) {
                    divider.layout(padLeft, y, padLeft + listWidth, y + dividerHeight);
                }
                y += dividerHeight;
            }
        }
    }
}
