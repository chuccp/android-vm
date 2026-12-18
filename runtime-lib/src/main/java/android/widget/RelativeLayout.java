package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.RelativeLayout（lib owner）。
 *
 * <p>按 AOSP 公开面实现常用相对定位规则（toRightOf/toLeftOf/above/below、
 * alignBaseline、alignLeft/Top/Right/Bottom、alignParent*、center*），未识别
 * 规则退化为左上 + 边距。绘制仍由宿主按场景节点完成。
 */
public class RelativeLayout extends FrameLayout {

    /** AOSP RelativeLayout 规则常量。 */
    public static final int TRUE = -1;
    public static final int LEFT_OF = 0;
    public static final int RIGHT_OF = 1;
    public static final int ABOVE = 2;
    public static final int BELOW = 3;
    public static final int ALIGN_BASELINE = 4;
    public static final int ALIGN_LEFT = 5;
    public static final int ALIGN_TOP = 6;
    public static final int ALIGN_RIGHT = 7;
    public static final int ALIGN_BOTTOM = 8;
    public static final int LEFT = 9;
    public static final int TOP = 10;
    public static final int RIGHT = 11;
    public static final int BOTTOM = 12;
    public static final int CENTER_VERTICAL = 13;
    public static final int CENTER_HORIZONTAL = 14;
    public static final int START = 15;
    public static final int END = 16;
    public static final int ALIGN_START = 17;
    public static final int ALIGN_END = 18;
    public static final int ALIGN_PARENT_LEFT = 19;
    public static final int ALIGN_PARENT_TOP = 20;
    public static final int ALIGN_PARENT_RIGHT = 21;
    public static final int ALIGN_PARENT_BOTTOM = 22;
    public static final int CENTER_IN_PARENT = 23;
    public static final int CENTER_HORIZONTAL_IN_PARENT = CENTER_HORIZONTAL;
    public static final int CENTER_VERTICAL_IN_PARENT = CENTER_VERTICAL;
    private static final int VERB_COUNT = 24;

    /** AOSP RelativeLayout 子项布局参数：rules + 边距。 */
    public static class LayoutParams extends ViewGroup.MarginLayoutParams {
        public boolean alignWithParent;
        private int[] rules;
        public int left, top, right, bottom;
        public int start, end;
        public int baseline;

        public LayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
            rules = new int[VERB_COUNT];
        }

        public LayoutParams(int width, int height) {
            super(width, height);
            rules = new int[VERB_COUNT];
        }

        public LayoutParams(ViewGroup.LayoutParams source) {
            super(source);
            rules = new int[VERB_COUNT];
        }

        public LayoutParams(ViewGroup.MarginLayoutParams source) {
            super(source);
            rules = new int[VERB_COUNT];
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            rules = new int[VERB_COUNT];
            if (source != null) {
                alignWithParent = source.alignWithParent;
                if (source.rules != null) {
                    System.arraycopy(source.rules, 0, rules, 0,
                            Math.min(rules.length, source.rules.length));
                }
                left = source.left; top = source.top; right = source.right; bottom = source.bottom;
                start = source.start; end = source.end; baseline = source.baseline;
            }
        }

        public void addRule(int verb) {
            addRule(verb, TRUE);
        }

        public void addRule(int verb, int anchor) {
            if (rules == null || verb < 0 || verb >= rules.length) return;
            rules[verb] = anchor;
            if (verb == START) rules[LEFT] = anchor;
            else if (verb == END) rules[RIGHT] = anchor;
        }

        public void removeRule(int verb) {
            if (rules == null || verb < 0 || verb >= rules.length) return;
            rules[verb] = 0;
            if (verb == START) rules[LEFT] = 0;
            else if (verb == END) rules[RIGHT] = 0;
        }

        public void removeAllRules() {
            if (rules != null) java.util.Arrays.fill(rules, 0);
        }

        public int getRule(int verb) {
            if (rules == null || verb < 0 || verb >= rules.length) return 0;
            return rules[verb];
        }

        public int[] getRules() {
            return rules;
        }
    }

    public RelativeLayout(Context context) {
        super(context);
    }

    public RelativeLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public RelativeLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public RelativeLayout(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private static int ruleOf(View child, int verb) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        if (p instanceof LayoutParams) return ((LayoutParams) p).getRule(verb);
        return 0;
    }

    private static int marginLeftOf(View child) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        return p instanceof ViewGroup.MarginLayoutParams ? ((ViewGroup.MarginLayoutParams) p).leftMargin : 0;
    }

    private static int marginTopOf(View child) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        return p instanceof ViewGroup.MarginLayoutParams ? ((ViewGroup.MarginLayoutParams) p).topMargin : 0;
    }

    private static int marginRightOf(View child) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        return p instanceof ViewGroup.MarginLayoutParams ? ((ViewGroup.MarginLayoutParams) p).rightMargin : 0;
    }

    private static int marginBottomOf(View child) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        return p instanceof ViewGroup.MarginLayoutParams ? ((ViewGroup.MarginLayoutParams) p).bottomMargin : 0;
    }

    private static boolean isGone(View child) {
        return child == null || child.getVisibility() == View.GONE;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        int desiredW = padH;
        int desiredH = padV;
        boolean hasMatchW = false;
        boolean hasMatchH = false;
        final int count = getChildCount();
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (isGone(child)) continue;
            ViewGroup.LayoutParams params = child.getLayoutParams();
            int width = params != null ? params.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            int height = params != null ? params.height : ViewGroup.LayoutParams.WRAP_CONTENT;
            int lm = marginLeftOf(child), rm = marginRightOf(child);
            int tm = marginTopOf(child), bm = marginBottomOf(child);
            int cws = getChildMeasureSpec(widthMeasureSpec, padH + lm + rm, width);
            int chs = getChildMeasureSpec(heightMeasureSpec, padV + tm + bm, height);
            child.measure(cws, chs);
            int cw = child.getMeasuredWidth() + lm + rm;
            int ch = child.getMeasuredHeight() + tm + bm;
            if (cw > desiredW) desiredW = cw;
            if (ch > desiredH) desiredH = ch;
            if (width == ViewGroup.LayoutParams.MATCH_PARENT) hasMatchW = true;
            if (height == ViewGroup.LayoutParams.MATCH_PARENT) hasMatchH = true;
        }
        if (hasMatchW && widthMode == MeasureSpec.AT_MOST) desiredW = Math.max(desiredW, widthSize + padH);
        if (hasMatchH && heightMode == MeasureSpec.AT_MOST) desiredH = Math.max(desiredH, heightSize + padV);
        setMeasuredDimension(resolveSize(desiredW, widthMeasureSpec),
                resolveSize(desiredH, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        final int parentW = r - l;
        final int parentH = b - t;
        final int padL = getPaddingLeft(), padT = getPaddingTop();
        final int padR = getPaddingRight(), padB = getPaddingBottom();
        final int count = getChildCount();
        if (count == 0) return;
        final View[] kids = new View[count];
        final int[] xs = new int[count], ys = new int[count];
        final int[] ws = new int[count], hs = new int[count];
        final boolean[] xr = new boolean[count], yr = new boolean[count];
        final boolean[] active = new boolean[count];
        int visible = 0;
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (isGone(child)) continue;
            active[i] = true;
            visible++;
            kids[i] = child;
            ws[i] = child.getMeasuredWidth();
            hs[i] = child.getMeasuredHeight();
            xs[i] = padL + marginLeftOf(child);
            ys[i] = padT + marginTopOf(child);
            xr[i] = false;
            yr[i] = false;
        }
        if (visible == 0) return;

        // 查找 anchor 子 view 的下标（anchor <= 0 表示父容器）。
        for (int pass = 0; pass < count + 2; pass++) {
            boolean progress = false;
            for (int i = 0; i < count; i++) {
                if (!active[i] || kids[i] == null) continue;
                View c = kids[i];
                int lm = marginLeftOf(c), rm = marginRightOf(c);
                int tm = marginTopOf(c), bm = marginBottomOf(c);
                ViewGroup.LayoutParams p = c.getLayoutParams();
                int lpW = p != null ? p.width : ViewGroup.LayoutParams.WRAP_CONTENT;
                int lpH = p != null ? p.height : ViewGroup.LayoutParams.WRAP_CONTENT;

                if (!xr[i]) {
                    int rParentR = ruleOf(c, ALIGN_PARENT_RIGHT);
                    int rCenterParent = ruleOf(c, CENTER_IN_PARENT);
                    int rCenterH = ruleOf(c, CENTER_HORIZONTAL);
                    int rRightOf = ruleOf(c, RIGHT_OF);
                    int rLeftOf = ruleOf(c, LEFT_OF);
                    int rAlignL = ruleOf(c, ALIGN_LEFT);
                    int rAlignR = ruleOf(c, ALIGN_RIGHT);
                    int rAlignStart = ruleOf(c, ALIGN_START);
                    int rAlignEnd = ruleOf(c, ALIGN_END);
                    int rParentL = ruleOf(c, ALIGN_PARENT_LEFT);
                    int rParentStart = ruleOf(c, 26); // 兼容延迟常量（见下）
                    boolean resolved = false;
                    if (rParentL != 0 || ruleOf(c, 19) == TRUE) {
                        // ALIGN_PARENT_LEFT / START
                        xs[i] = padL + lm; xr[i] = true; progress = true; resolved = true;
                    }
                    if (!resolved && rParentR != 0) {
                        xs[i] = parentW - padR - rm - ws[i]; xr[i] = true; progress = true; resolved = true;
                    }
                    if (!resolved && (rCenterParent != 0 || rCenterH != 0)) {
                        int anchor = rCenterParent != 0 ? rCenterParent : rCenterH;
                        if (anchor <= 0) {
                            xs[i] = padL + (parentW - padL - padR - ws[i]) / 2; xr[i] = true; progress = true; resolved = true;
                        } else {
                            int ai = indexOfId(active, kids, anchor);
                            if (ai >= 0 && xr[ai]) {
                                xs[i] = xs[ai] + (ws[ai] - ws[i]) / 2; xr[i] = true; progress = true; resolved = true;
                            }
                        }
                    }
                    if (!resolved && rRightOf != 0) {
                        if (rRightOf == TRUE) {
                            xs[i] = padL + lm; xr[i] = true; progress = true; resolved = true;
                        } else {
                            int ai = indexOfId(active, kids, rRightOf);
                            if (ai >= 0 && xr[ai]) {
                                xs[i] = xs[ai] + ws[ai] + marginRightOf(kids[ai]) + lm; xr[i] = true; progress = true; resolved = true;
                            }
                        }
                    }
                    if (!resolved && rLeftOf != 0) {
                        if (rLeftOf == TRUE) {
                            xs[i] = parentW - padR - rm - ws[i]; xr[i] = true; progress = true; resolved = true;
                        } else {
                            int ai = indexOfId(active, kids, rLeftOf);
                            if (ai >= 0 && xr[ai]) {
                                xs[i] = xs[ai] - marginLeftOf(kids[ai]) - rm - ws[i]; xr[i] = true; progress = true; resolved = true;
                            }
                        }
                    }
                    int alignAnchor = rAlignL != 0 ? rAlignL : (rAlignR != 0 ? rAlignR : 0);
                    if (!resolved && alignAnchor != 0) {
                        int ai = alignAnchor == TRUE ? -1 : indexOfId(active, kids, alignAnchor);
                        if (ai == -1) {
                            xs[i] = rAlignL != 0 ? padL + lm : parentW - padR - rm - ws[i];
                            xr[i] = true; progress = true; resolved = true;
                        } else if (ai >= 0 && xr[ai]) {
                            xs[i] = rAlignL != 0 ? xs[ai] + lm : xs[ai] + ws[ai] - ws[i] - rm;
                            xr[i] = true; progress = true; resolved = true;
                        }
                    }
                    if (!resolved && (rAlignStart != 0 || rAlignEnd != 0)) {
                        int anchor = rAlignStart != 0 ? rAlignStart : rAlignEnd;
                        boolean start = rAlignStart != 0;
                        int ai = anchor == TRUE ? -1 : indexOfId(active, kids, anchor);
                        if (ai == -1) {
                            xs[i] = start ? padL + lm : parentW - padR - rm - ws[i];
                            xr[i] = true; progress = true; resolved = true;
                        } else if (ai >= 0 && xr[ai]) {
                            xs[i] = start ? xs[ai] + lm : xs[ai] + ws[ai] - ws[i] - rm;
                            xr[i] = true; progress = true; resolved = true;
                        }
                    }
                    if (!resolved) {
                        // 无水平规则：相对父容器左上叠加（FrameLayout 退化语义）
                        xr[i] = true; progress = true;
                    }
                }

                if (!yr[i]) {
                    int rBaseline = ruleOf(c, ALIGN_BASELINE);
                    int rCenterParent = ruleOf(c, CENTER_IN_PARENT);
                    int rCenterV = ruleOf(c, CENTER_VERTICAL);
                    int rBelow = ruleOf(c, BELOW);
                    int rAbove = ruleOf(c, ABOVE);
                    int rParentT = ruleOf(c, ALIGN_PARENT_TOP);
                    int rParentB = ruleOf(c, ALIGN_PARENT_BOTTOM);
                    int rAlignT = ruleOf(c, ALIGN_TOP);
                    int rAlignB = ruleOf(c, ALIGN_BOTTOM);
                    boolean resolvedB = false;
                    if (rParentT != 0) {
                        ys[i] = padT + tm; yr[i] = true; progress = true; resolvedB = true;
                    }
                    if (!resolvedB && rParentB != 0) {
                        ys[i] = parentH - padB - bm - hs[i]; yr[i] = true; progress = true; resolvedB = true;
                    }
                    if (!resolvedB && (rCenterParent != 0 || rCenterV != 0)) {
                        int anchor = rCenterParent != 0 ? rCenterParent : rCenterV;
                        if (anchor <= 0) {
                            ys[i] = padT + (parentH - padT - padB - hs[i]) / 2; yr[i] = true; progress = true; resolvedB = true;
                        } else {
                            int ai = indexOfId(active, kids, anchor);
                            if (ai >= 0 && yr[ai]) {
                                ys[i] = ys[ai] + (hs[ai] - hs[i]) / 2; yr[i] = true; progress = true; resolvedB = true;
                            }
                        }
                    }
                    if (!resolvedB && rCenterInParentY(c) != 0) {
                        ys[i] = padT + (parentH - padT - padB - hs[i]) / 2; yr[i] = true; progress = true; resolvedB = true;
                    }
                    if (!resolvedB && rBelow != 0) {
                        if (rBelow == TRUE) {
                            ys[i] = padT + tm; yr[i] = true; progress = true; resolvedB = true;
                        } else {
                            int ai = indexOfId(active, kids, rBelow);
                            if (ai >= 0 && yr[ai]) {
                                ys[i] = ys[ai] + hs[ai] + marginBottomOf(kids[ai]) + tm; yr[i] = true; progress = true; resolvedB = true;
                            }
                        }
                    }
                    if (!resolvedB && rAbove != 0) {
                        if (rAbove == TRUE) {
                            ys[i] = parentH - padB - bm - hs[i]; yr[i] = true; progress = true; resolvedB = true;
                        } else {
                            int ai = indexOfId(active, kids, rAbove);
                            if (ai >= 0 && yr[ai]) {
                                ys[i] = ys[ai] - marginTopOf(kids[ai]) - bm - hs[i]; yr[i] = true; progress = true; resolvedB = true;
                            }
                        }
                    }
                    if (!resolvedB && (rAlignT != 0 || rAlignB != 0)) {
                        int anchor = rAlignT != 0 ? rAlignT : rAlignB;
                        int ai = anchor == TRUE ? -1 : indexOfId(active, kids, anchor);
                        if (ai == -1) {
                            ys[i] = rAlignT != 0 ? padT + tm : parentH - padB - bm - hs[i];
                            yr[i] = true; progress = true; resolvedB = true;
                        } else if (ai >= 0 && yr[ai]) {
                            ys[i] = rAlignT != 0 ? ys[ai] + tm : ys[ai] + hs[ai] - hs[i] - bm;
                            yr[i] = true; progress = true; resolvedB = true;
                        }
                    }
                    if (rBaseline != 0) {
                        int ai = rBaseline == TRUE ? -1 : indexOfId(active, kids, rBaseline);
                        int ab = ai >= 0 ? kids[ai].getBaseline() : -1;
                        int cb = c.getBaseline();
                        if (ai == -1) {
                            ys[i] = padT + tm;
                            yr[i] = true; progress = true; resolvedB = true;
                        } else if (ai >= 0 && yr[ai]) {
                            if (ab >= 0 && cb >= 0) {
                                ys[i] = ys[ai] + ab - cb;
                            } else {
                                ys[i] = ys[ai] + (hs[ai] - hs[i]) / 2;
                            }
                            yr[i] = true; progress = true; resolvedB = true;
                        }
                    }
                    if (!resolvedB) {
                        yr[i] = true; progress = true;
                    }
                }
            }
            if (!progress) break;
        }

        for (int i = 0; i < count; i++) {
            if (!active[i] || kids[i] == null) continue;
            View c = kids[i];
            int lm = marginLeftOf(c), rm = marginRightOf(c);
            ViewGroup.LayoutParams p = c.getLayoutParams();
            int lpW = p != null ? p.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            int lpWFinal = ws[i];
            if (lpW == ViewGroup.LayoutParams.MATCH_PARENT && hasHorizontalRule(c)) {
                lpWFinal = Math.max(0, parentW - padR - rm - xs[i]);
            } else if (lpW == ViewGroup.LayoutParams.MATCH_PARENT) {
                lpWFinal = Math.max(0, parentW - padL - padR - lm - rm);
            }
            xs[i] = Math.max(0, xs[i]);
            ys[i] = Math.max(0, ys[i]);
            c.layout(xs[i], ys[i], xs[i] + lpWFinal, ys[i] + hs[i]);
        }
    }

    private static int rCenterInParentY(View c) {
        ViewGroup.LayoutParams p = c.getLayoutParams();
        if (p instanceof LayoutParams) return ((LayoutParams) p).getRule(CENTER_IN_PARENT);
        return 0;
    }

    private static boolean hasHorizontalRule(View c) {
        return ruleOf(c, RIGHT_OF) != 0 || ruleOf(c, LEFT_OF) != 0
                || ruleOf(c, ALIGN_LEFT) != 0 || ruleOf(c, ALIGN_RIGHT) != 0;
    }

    private static int indexOfId(boolean[] active, View[] kids, int id) {
        if (id <= 0) return -1;
        for (int i = 0; i < kids.length; i++) {
            if (!active[i] || kids[i] == null) continue;
            if (kids[i].getId() == id) return i;
        }
        return -1;
    }

    @Override
    protected ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    @Override
    protected ViewGroup.LayoutParams generateLayoutParams(ViewGroup.LayoutParams source) {
        if (source instanceof LayoutParams) return new LayoutParams((LayoutParams) source);
        if (source instanceof ViewGroup.MarginLayoutParams) return new LayoutParams((ViewGroup.MarginLayoutParams) source);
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
}
