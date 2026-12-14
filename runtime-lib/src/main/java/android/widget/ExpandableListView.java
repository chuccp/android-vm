package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
/**
 * Guest 侧 android.widget.ExpandableListView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 *
 * <p>此前该控件只是空壳（适配器行从不物化，260dp 区域恒为空白）；上一轮补了
 * 行物化，但仍是「裸文本行纵向堆叠」——直装里组行有展开指示器（▴/▾）、行间有
 * 1dp 分隔线、行高 192px（64dp），桥接侧全无。这里补齐这三样：
 * <ul>
 *   <li>行视图由适配器生成，按整行宽测量；</li>
 *   <li>每行之后插一条 1dp（density 3 下 3px）、颜色 #D8DBDA 的分隔线；</li>
 *   <li>组行左侧画展开指示器：两条绕左上角旋转的细长矩形（当前项在宿主画布上
 *       按节点 matrix 旋转），几何取直装实测墨迹框（行内 x 29..65、y 83..103，
 *       展开为 ▴、收起为 ▾）。</li>
 * </ul>
 */
public class ExpandableListView extends FrameLayout {

    public ExpandableListView(Context context) {
        super(context);
    }

    public ExpandableListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr,
                              int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    /** 直装实测：行间分隔线颜色。 */
    private static final int DIVIDER_COLOR = 0xFFD8DBDA;
    /** 直装实测：组指示器墨迹颜色。 */
    private static final int INDICATOR_COLOR = 0xFFB8BBBA;
    /** 指示器两臂相对行左上角的端点（px @ density 3）：顶点 (47,83)，臂端 (29,103)/(65,103)。 */
    private static final float INDICATOR_APEX_X_DP = 15.67f;
    private static final float INDICATOR_APEX_Y_EXPANDED_DP = 27.67f;
    private static final float INDICATOR_APEX_Y_COLLAPSED_DP = 34.33f;
    private static final float INDICATOR_ARM_DX_DP = 6f;
    private static final float INDICATOR_ARM_DY_DP = 6.67f;
    /** 指示器线宽：直装墨迹约 60 个 #B8BBBA 像素，2px 线宽实测最接近。 */
    private static final float INDICATOR_STROKE_DP = 0.67f;
    /** 臂长按端点距离的 0.96 收一点：2px 线宽会把墨迹框撑大 1px（直装 36×20）。 */
    private static final float INDICATOR_ARM_SCALE = 0.96f;

    private ExpandableListAdapter mAdapter;
    private final Set<Integer> expandedGroups = new HashSet<>();

    private final List<View> mRowViews = new ArrayList<>();
    private final List<Boolean> mRowIsGroup = new ArrayList<>();
    private final List<Boolean> mRowExpanded = new ArrayList<>();
    private final List<View> mDividers = new ArrayList<>();
    private final List<View> mIndicatorArms = new ArrayList<>();
    private final List<Boolean> mArmExpanded = new ArrayList<>();

    /** AOSP 同形：可展开列表适配器（描述符必须是 ExpandableListAdapter）。 */
    public <T extends ExpandableListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildRows();
    }

    public ExpandableListAdapter getExpandableListAdapter() {
        return mAdapter;
    }

    private float density() {
        if (getContext() != null && getContext().getResources() != null) {
            float density = getContext().getResources().getDisplayMetrics().density;
            if (density > 0f) return density;
        }
        return 3.0f;
    }

    /** 逐组、逐子项生成真实行视图，并补分隔线与组指示器。 */
    private void rebuildRows() {
        removeAllViews();
        mRowViews.clear();
        mRowIsGroup.clear();
        mRowExpanded.clear();
        mDividers.clear();
        mIndicatorArms.clear();
        mArmExpanded.clear();
        if (mAdapter == null) return;

        final int groups = mAdapter.getGroupCount();
        for (int g = 0; g < groups; g++) {
            final boolean expanded = isGroupExpanded(g);
            addRow(mAdapter.getGroupView(g, expanded, null, this), true, expanded);
            if (!expanded) continue;
            final int children = mAdapter.getChildrenCount(g);
            for (int c = 0; c < children; c++) {
                addRow(mAdapter.getChildView(g, c, c == children - 1, null, this),
                        false, false);
            }
        }
        requestLayout();
        invalidate();
        android.content.VmContext.requestLayout(this);
    }

    private void addRow(View row, boolean group, boolean expanded) {
        if (row == null) return;
        mRowViews.add(row);
        mRowIsGroup.add(group);
        mRowExpanded.add(expanded);
        addView(row);

        View divider = new View(getContext());
        divider.setBackgroundColor(DIVIDER_COLOR);
        mDividers.add(divider);
        addView(divider);

        if (group) {
            for (int arm = 0; arm < 2; arm++) {
                View view = new View(getContext());
                view.setBackgroundColor(INDICATOR_COLOR);
                mIndicatorArms.add(view);
                mArmExpanded.add(expanded);
                addView(view);
            }
        }
    }

    private int dividerHeight() {
        return Math.max(1, Math.round(density()));
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        final int rowWidth = Math.max(0, widthSize - padH);

        final int dividerHeight = dividerHeight();
        final float density = density();
        final int armLength = (int) Math.round(
                Math.hypot(INDICATOR_ARM_DX_DP, INDICATOR_ARM_DY_DP) * density
                        * INDICATOR_ARM_SCALE);
        final int armStroke = Math.max(1, Math.round(INDICATOR_STROKE_DP * density));

        int total = 0;
        for (int i = 0; i < mRowViews.size(); i++) {
            View row = mRowViews.get(i);
            row.measure(MeasureSpec.makeMeasureSpec(rowWidth, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            total += row.getMeasuredHeight() + dividerHeight;
        }
        for (int i = 0; i < mDividers.size(); i++) {
            mDividers.get(i).measure(
                    MeasureSpec.makeMeasureSpec(rowWidth, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(dividerHeight, MeasureSpec.EXACTLY));
        }
        for (int i = 0; i < mIndicatorArms.size(); i++) {
            mIndicatorArms.get(i).measure(
                    MeasureSpec.makeMeasureSpec(armLength, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(armStroke, MeasureSpec.EXACTLY));
        }

        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int height = total + padV;
        if (heightMode == MeasureSpec.EXACTLY) height = heightSize;
        else if (heightMode == MeasureSpec.AT_MOST) height = Math.min(height, heightSize);

        int width = widthSize;
        if (widthMode == MeasureSpec.UNSPECIFIED) width = rowWidth + padH;
        setMeasuredDimension(Math.max(0, width), Math.max(0, height));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int width = Math.max(0, getMeasuredWidth()
                - getPaddingLeft() - getPaddingRight());
        final int dividerHeight = dividerHeight();
        final float density = density();
        final float apexX = INDICATOR_APEX_X_DP * density;
        final float armDx = INDICATOR_ARM_DX_DP * density;
        final float armDy = INDICATOR_ARM_DY_DP * density;
        final float armAngle = (float) Math.toDegrees(Math.atan2(armDy, armDx));

        int y = padTop;
        int armIndex = 0;
        for (int i = 0; i < mRowViews.size(); i++) {
            View row = mRowViews.get(i);
            final int rowHeight = row.getMeasuredHeight();
            row.layout(padLeft, y, padLeft + width, y + rowHeight);

            if (mRowIsGroup.get(i)) {
                final boolean expanded = mRowExpanded.get(i);
                final int apexY = y + Math.round((expanded
                        ? INDICATOR_APEX_Y_EXPANDED_DP : INDICATOR_APEX_Y_COLLAPSED_DP)
                        * density);
                final int apexLeft = padLeft + Math.round(apexX);
                for (int arm = 0; arm < 2; arm++) {
                    if (armIndex >= mIndicatorArms.size()) break;
                    View view = mIndicatorArms.get(armIndex++);
                    // 展开（▴）：两臂从顶点向右下 / 左下；收起（▾）：向右上 / 左上。
                    final float degrees;
                    if (expanded) {
                        degrees = arm == 0 ? armAngle : 180f - armAngle;
                    } else {
                        degrees = arm == 0 ? -armAngle : -(180f - armAngle);
                    }
                    view.setRotation(degrees);
                    // 宿主按节点左上角旋转：把矩形起点沿法线回退半个线宽，
                    // 让细线正好压在"顶点 → 臂端"的连线上。
                    final float radians = (float) Math.toRadians(degrees);
                    final float stroke = view.getMeasuredHeight();
                    final int originX = apexLeft
                            + Math.round((stroke * 0.5f) * (float) Math.sin(radians));
                    final int originY = apexY
                            - Math.round((stroke * 0.5f) * (float) Math.cos(radians));
                    view.layout(originX, originY,
                            originX + view.getMeasuredWidth(),
                            originY + view.getMeasuredHeight());
                }
            }

            y += rowHeight;
            if (i < mDividers.size()) {
                View divider = mDividers.get(i);
                divider.layout(padLeft, y, padLeft + width, y + dividerHeight);
                y += dividerHeight;
            }
        }
    }

    public void setOnChildClickListener(Object listener) {
    }

    public void setOnGroupClickListener(Object listener) {
    }

    public void setOnGroupCollapseListener(Object listener) {
    }

    public void setOnGroupExpandListener(Object listener) {
    }

    public boolean collapseGroup(int groupPos) {
        if (!expandedGroups.remove(groupPos)) return false;
        rebuildRows();
        return true;
    }

    public boolean expandGroup(int groupPos) {
        if (!expandedGroups.add(groupPos)) return false;
        rebuildRows();
        return true;
    }

    public boolean isGroupExpanded(int groupPosition) {
        return expandedGroups.contains(groupPosition);
    }

    public int getFlatPositionForConnector(int flatListPosition) {
        return flatListPosition;
    }
}
