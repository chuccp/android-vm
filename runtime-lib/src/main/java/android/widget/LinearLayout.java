package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.LinearLayout（lib owner）。
 *
 * <p>只提供“按方向线性摆放”的容器语义与子视图登记：measure/layout 先按
 * AOSP 的默认行为做最简单的累积，具体像素细节由渲染管线后续对齐。
 * 存在这个类的意义在于让 guest 的 addView 真正写入 VM 的 mChildren，
 * 从而让场景导出能看到完整视图树。
 */
public class LinearLayout extends ViewGroup {

    public static final int HORIZONTAL = 0;
    public static final int VERTICAL = 1;

    private int mOrientation = HORIZONTAL;

    public LinearLayout(Context context) {
        super(context);
    }

    public LinearLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public LinearLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public LinearLayout(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private int mGravity = -1;
    private float mWeightSum = 0f;
    private boolean mBaselineAligned = true;

    /** AOSP 同形：子项对齐（自定义容器常直接调用）。 */
    public void setGravity(int gravity) {
        mGravity = gravity;
    }

    public int getGravity() {
        return mGravity;
    }

    public void setHorizontalGravity(int horizontalGravity) {
    }

    public void setVerticalGravity(int verticalGravity) {
    }

    public void setWeightSum(float weightSum) {
        mWeightSum = weightSum;
    }

    public float getWeightSum() {
        return mWeightSum;
    }

    public void setShowDividers(int showDividers) {
    }

    public void setDividerDrawable(android.graphics.drawable.Drawable divider) {
    }

    public void setBaselineAligned(boolean baselineAligned) {
        mBaselineAligned = baselineAligned;
    }

    public boolean isBaselineAligned() {
        return mBaselineAligned;
    }

    public void setOrientation(int orientation) {
        mOrientation = orientation;
    }

    public int getOrientation() {
        return mOrientation;
    }

    /**
     * AOSP LinearLayout 测量口径：逐子按 getChildMeasureSpec 下发，主轴累加、交叉轴
     * 取最大值，最后用 resolveSize 收敛自身尺寸；0dp + weight 子项在第二遍分剩余空间。
     *
     * <p>此前实现直接拿 `MeasureSpec.getSize(parentSpec)` 当子项规格：父规格为
     * UNSPECIFIED（ScrollView 给内容的正常口径）时 getSize 就是 0，于是子层收到
     * AT_MOST(0)，所有文本/控件高度测成 0（场景节点 bounds=0,0,w,0，整屏空白）。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final boolean vertical = mOrientation == VERTICAL;
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();

        int mainUsed = 0;
        int maxWidth = 0;
        int maxHeight = 0;
        float totalWeight = 0f;

        // 第一遍：非“0dp + weight”子项常规测量。
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            ViewGroup.LayoutParams lp = child.getLayoutParams();
            final int cw = lp != null ? lp.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            final int ch = lp != null ? lp.height : ViewGroup.LayoutParams.WRAP_CONTENT;
            final float weight = lp instanceof LayoutParams ? ((LayoutParams) lp).weight : 0f;
            // AOSP measureChildWithMargins：子项规格要扣掉自身 margin，主轴累加
            // 也必须带上 margin（onLayout 按 margin 定位，测量漏算会让内容溢出父容器）。
            int ml = 0, mt = 0, mr = 0, mb = 0;
            if (lp instanceof ViewGroup.MarginLayoutParams) {
                ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
                ml = mlp.leftMargin;
                mt = mlp.topMargin;
                mr = mlp.rightMargin;
                mb = mlp.bottomMargin;
            }
            if (weight > 0f && (vertical ? ch : cw) == 0) {
                // AOSP：0dp+weight 子项第一遍按主轴 UNSPECIFIED(0) 先量一次，只取
                // 交叉轴尺寸（横向容器的卡片高度 / 纵向容器的卡片宽度），主轴空间
                // 留到第二遍分配。此前整段 continue 跳过，交叉轴永远是 0：
                // 组件实验室页两张并列卡片被压成 0 高，下一段标题直接叠上来。
                totalWeight += weight;
                final int probeWidthSpec = vertical
                        ? ViewGroup.getChildMeasureSpec(widthMeasureSpec, padH + ml + mr, cw)
                        : MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
                final int probeHeightSpec = vertical
                        ? MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
                        : ViewGroup.getChildMeasureSpec(heightMeasureSpec, padV + mt + mb, ch);
                child.measure(probeWidthSpec, probeHeightSpec);
                maxWidth = Math.max(maxWidth, child.getMeasuredWidth() + ml + mr);
                maxHeight = Math.max(maxHeight, child.getMeasuredHeight() + mt + mb);
                // AOSP measureVertical/measureHorizontal 第一遍仍把 margin 计入
                // mTotalLength；否则 weight 第二遍会把 margin 再叠加一次导致
                // 2 张卡片总宽超出父内容区。
                mainUsed += vertical ? mt + mb : ml + mr;
                continue;
            }
            // AOSP：主轴要扣掉前面子项已占的空间（横向容器不扣会让同一行
            // 的第二个 match_parent 子项也拿满宽，物化后与第一个重叠）。
            final int childWidthSpec = ViewGroup.getChildMeasureSpec(
                    widthMeasureSpec, padH + ml + mr + (vertical ? 0 : mainUsed), cw);
            final int childHeightSpec = ViewGroup.getChildMeasureSpec(
                    heightMeasureSpec, padV + mt + mb + (vertical ? mainUsed : 0), ch);
            child.measure(childWidthSpec, childHeightSpec);
            maxWidth = Math.max(maxWidth, child.getMeasuredWidth() + ml + mr);
            maxHeight = Math.max(maxHeight, child.getMeasuredHeight() + mt + mb);
            mainUsed += vertical
                    ? child.getMeasuredHeight() + mt + mb
                    : child.getMeasuredWidth() + ml + mr;
            if (weight > 0f) totalWeight += weight;
        }

        // AOSP：主轴（vertical=高，horizontal=宽）取子项累加值，交叉轴取子项最大值。
        // 早前主轴误用 maxHeight，竖向容器里多子项的高度被压成「最高的那一个」，
        // 抽屉 header 因此只算出 padding+标题（192px），副标题被挤出可视高度。
        final int mainTotal = mainUsed + (vertical ? padV : padH);
        int measuredWidth = View.resolveSize(
                Math.max(vertical ? maxWidth + padH : mainTotal, getSuggestedMinimumWidth()),
                widthMeasureSpec);
        int measuredHeight = View.resolveSize(
                Math.max(vertical ? mainTotal : maxHeight + padV, getSuggestedMinimumHeight()),
                heightMeasureSpec);

        // 第二遍：weight 子项按主轴剩余空间精确下发（AOSP：剩余 = 自身主轴 - 已用）。
        if (totalWeight > 0f) {
            // AOSP：剩余空间按父规格给出的主轴尺寸计算（heightSize/widthSize），
            // 不是自身 wrap 后的 measuredHeight —— 根容器 match_parent 收到
            // AT_MOST 规格且只有 0dp+weight 子项时，自身 measuredHeight 先算出 0，
            // 若拿它当剩余空间，weight 子项永远拿不到高度（Dialog 根 LinearLayout
            // 高度变 0）。AOSP measureVertical 用 heightSize - mTotalLength 分配。
            final int mainSize = vertical
                    ? MeasureSpec.getSize(heightMeasureSpec) - padV
                    : MeasureSpec.getSize(widthMeasureSpec) - padH;
            int remaining = Math.max(mainSize - mainUsed, 0);
            int consumed = 0;
            // AOSP：mWeightSum（android:weightSum）> 0 时作为权重分母，
            // 只分配对应比例，剩余空间保留（Dialog 根 weightSum=2、单子项 weight=1
            // 时子卡片只占可用高度一半并居中）。
            float remainingWeight = mWeightSum > 0f ? mWeightSum : totalWeight;
            for (int i = 0; i < getChildCount(); i++) {
                View child = getChildAt(i);
                if (child == null || child.getVisibility() == GONE) continue;
                ViewGroup.LayoutParams lp = child.getLayoutParams();
                final float weight = lp instanceof LayoutParams ? ((LayoutParams) lp).weight : 0f;
                if (weight <= 0f) continue;
                final int cw = lp.width;
                final int ch = lp.height;
                int ml = 0, mt = 0, mr = 0, mb = 0;
                if (lp instanceof ViewGroup.MarginLayoutParams) {
                    ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
                    ml = mlp.leftMargin;
                    mt = mlp.topMargin;
                    mr = mlp.rightMargin;
                    mb = mlp.bottomMargin;
                }
                // AOSP 逐子消耗剩余空间：share 按当前剩余像素 delta 与剩余权重
                // remainingWeight 计算，并扣减 delta/remainingWeight。像素余数
                // 落到最后一个 weight 子项（两张 1:1 卡片因此是 202/203 而非
                // 各 207 并溢出父容器）。
                final int share = remainingWeight <= 0f ? 0
                        : (int) ((long) remaining * weight / remainingWeight);
                remainingWeight -= weight;
                remaining -= share;
                consumed += share;
                // AOSP measureVertical/measureHorizontal 第二遍：weight 子项都按
                // 自身已测主轴尺寸 + share 重新 EXACTLY 测量（不只是 0dp 子项）。
                // 已固定高度的 weight 子项同样要吃掉剩余空间，否则后面的兄弟
                // 会跟着上移、底部留大片空白（隐私弹框的正文 TextView 即
                // height=53dp + weight=1）。
                final boolean zeroMain = (vertical ? ch : cw) == 0;
                final int childWidthSpec;
                final int childHeightSpec;
                if (vertical) {
                    final int h = zeroMain
                            ? share : child.getMeasuredHeight() + share;
                    childWidthSpec = ViewGroup.getChildMeasureSpec(
                            widthMeasureSpec, padH + ml + mr, cw);
                    childHeightSpec = MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY);
                } else {
                    final int w = zeroMain
                            ? share : child.getMeasuredWidth() + share;
                    childWidthSpec = MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY);
                    childHeightSpec = ViewGroup.getChildMeasureSpec(
                            heightMeasureSpec, padV + mt + mb, ch);
                }
                child.measure(childWidthSpec, childHeightSpec);
            }
            if (vertical) {
                measuredHeight = View.resolveSize(Math.max(measuredHeight, padV + mainUsed + consumed),
                        heightMeasureSpec);
            } else {
                measuredWidth = View.resolveSize(Math.max(measuredWidth, padH + mainUsed + consumed),
                        widthMeasureSpec);
            }
        }

        setMeasuredDimension(measuredWidth, measuredHeight);
    }

    /** AOSP 同形：LinearLayout 子项布局参数（weight + gravity）。 */
    public static class LayoutParams extends ViewGroup.MarginLayoutParams {

        /** AOSP 同形：未指定 gravity。 */
        public static final int UNSPECIFIED_GRAVITY = -1;

        public float weight;
        public int gravity = UNSPECIFIED_GRAVITY;

        public LayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
            if (context == null || attrs == null) return;
            android.content.res.TypedArray a = context.obtainStyledAttributes(
                    attrs, new int[] { android.R.attr.layout_weight, android.R.attr.layout_gravity });
            this.weight = a.getFloat(0, 0f);
            if (a.hasValue(1)) {
                this.gravity = a.getInt(1, UNSPECIFIED_GRAVITY);
            }
            a.recycle();
        }

        public LayoutParams(int width, int height) {
            super(width, height);
        }

        public LayoutParams(int width, int height, float weight) {
            super(width, height);
            this.weight = weight;
        }

        public LayoutParams(ViewGroup.LayoutParams source) {
            super(source);
        }

        public LayoutParams(ViewGroup.MarginLayoutParams source) {
            super(source);
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            if (source != null) {
                this.weight = source.weight;
                this.gravity = source.gravity;
            }
        }
    }

    @Override
    protected ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
    }

    @Override
    protected ViewGroup.LayoutParams generateLayoutParams(ViewGroup.LayoutParams source) {
        if (source instanceof MarginLayoutParams) {
            return new LayoutParams((MarginLayoutParams) source);
        }
        return new LayoutParams(source);
    }

    @Override
    public ViewGroup.LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    @Override
    protected boolean checkLayoutParams(ViewGroup.LayoutParams params) {
        return params instanceof LayoutParams;
    }

    /**
     * AOSP LinearLayout 摆放口径：起点取 padding，逐子叠加 margin；不再忽略
     * padding/margin —— 忽略时所有文本块紧贴、整页没有段间距（实证：截图里
     * 每行文字互相顶住）。
     */
    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        final boolean vertical = mOrientation == VERTICAL;
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int contentW = Math.max(0, (right - left) - padLeft - getPaddingRight());
        final int contentH = Math.max(0, (bottom - top) - padTop - getPaddingBottom());
        // 容器 gravity：主轴整体偏移，交叉轴逐子对齐（AOSP LinearLayout 口径）。
        // 此前只存 mGravity 从不使用，gravity="center" 的卡片里子项仍从 padding
        // 左上角排：实测组件实验室两张 88dp 卡片标题比直装偏上 45px 且左对齐。
        final int hGrav = mGravity < 0 ? 0 : (mGravity & 0x07);
        final int vGrav = mGravity < 0 ? 0 : ((mGravity >> 4) & 0x07);
        int usedMain = 0;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            int ml = 0, mt = 0, mr = 0, mb = 0;
            ViewGroup.LayoutParams raw = child.getLayoutParams();
            if (raw instanceof ViewGroup.MarginLayoutParams) {
                ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) raw;
                ml = mlp.leftMargin; mt = mlp.topMargin;
                mr = mlp.rightMargin; mb = mlp.bottomMargin;
            }
            usedMain += vertical
                    ? child.getMeasuredHeight() + mt + mb
                    : child.getMeasuredWidth() + ml + mr;
        }
        // AOSP 口径不夹断负剩余：子项总尺寸超过容器且 gravity 居中/末尾时，
        // 起始偏移为负（如 63px 底部导航内放 117px 高、bottom 对齐的 tab 项，
        // 其 top = 63 - 117 - bottomMargin = -58）。
        final int mainSlack = (vertical ? contentH : contentW) - usedMain;
        final int mainOffset = Math.round(mainSlack * gravityFactor(vertical ? vGrav : hGrav));
        final int crossGrav = vertical ? hGrav : vGrav;
        int cursorX = padLeft;
        int cursorY = padTop;
        if (vertical) cursorY += mainOffset; else cursorX += mainOffset;
        int maxBaseline = -1;
        if (!vertical && mBaselineAligned) {
            for (int i = 0; i < getChildCount(); i++) {
                View child = getChildAt(i);
                if (child == null || child.getVisibility() == GONE) continue;
                int b = child.getBaseline();
                if (b >= 0) maxBaseline = Math.max(maxBaseline, b + child.getTop());
            }
        }
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            final int childWidth = child.getMeasuredWidth();
            final int childHeight = child.getMeasuredHeight();
            int ml = 0, mt = 0, mr = 0, mb = 0;
            ViewGroup.LayoutParams raw = child.getLayoutParams();
            if (raw instanceof ViewGroup.MarginLayoutParams) {
                ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) raw;
                ml = mlp.leftMargin;
                mt = mlp.topMargin;
                mr = mlp.rightMargin;
                mb = mlp.bottomMargin;
            }
            // AOSP LinearLayout.layoutVertical/Horizontal：子项自身
            // layout_gravity（LayoutParams.gravity）优先，未指定时才回退父容器
            // gravity 的交叉轴分量。此前只看 mGravity，XML 里靠
            // layout_gravity="center_horizontal" 居中的 logo 等子项被摆到
            // 起始边（与直装不一致）。
            int childGravity = mGravity;
            if (raw instanceof LinearLayout.LayoutParams) {
                int lg = ((LinearLayout.LayoutParams) raw).gravity;
                if (lg != LayoutParams.UNSPECIFIED_GRAVITY) childGravity = lg;
            }
            final int childHGrav = childGravity < 0 ? 0 : (childGravity & 0x07);
            final int childVGrav = childGravity < 0 ? 0 : ((childGravity >> 4) & 0x07);
            if (vertical) {
                final int crossSlack = contentW - (childWidth + ml + mr);
                final int childLeft = cursorX + ml
                        + Math.round(crossSlack * gravityFactor(childHGrav));
                final int childTop = cursorY + mt;
                child.layout(childLeft, childTop, childLeft + childWidth, childTop + childHeight);
                cursorY = childTop + childHeight + mb;
            } else {
                final int crossSlack = contentH - (childHeight + mt + mb);
                final int childLeft = cursorX + ml;
                int childTop = cursorY + mt
                        + Math.round(crossSlack * gravityFactor(childVGrav));
                if (mBaselineAligned && childVGrav == 0 && maxBaseline >= 0) {
                    int cb = child.getBaseline();
                    // AOSP 横向 LinearLayout 默认按首行基线对齐（标签与 EditText
                    // 同一行时两者文本基线一致，标签在输入框高度内垂直居中）。
                    if (cb >= 0) {
                        childTop = cursorY + maxBaseline - cb;
                    }
                }
                child.layout(childLeft, childTop, childLeft + childWidth, childTop + childHeight);
                cursorX = childLeft + childWidth + mr;
            }
        }
    }

    /** gravity 换算成 0..1 的偏移比例（center=0.5、right/bottom=1）。 */
    private static float gravityFactor(int gravity) {
        if (gravity == 1) return 0.5f;   // CENTER_HORIZONTAL / CENTER_VERTICAL
        if (gravity == 5) return 1f;     // RIGHT / BOTTOM
        return 0f;
    }
}
