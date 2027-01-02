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

    /** AOSP RelativeLayout 规则常量（与 android.jar 一致）。 */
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
    public static final int CENTER_IN_PARENT = 15;
    public static final int START_OF = 16;
    public static final int END_OF = 17;
    public static final int ALIGN_START = 18;
    public static final int ALIGN_END = 19;
    public static final int ALIGN_PARENT_START = 20;
    public static final int ALIGN_PARENT_END = 21;
    public static final int ALIGN_PARENT_LEFT = LEFT;
    public static final int ALIGN_PARENT_TOP = TOP;
    public static final int ALIGN_PARENT_RIGHT = RIGHT;
    public static final int ALIGN_PARENT_BOTTOM = BOTTOM;
    public static final int CENTER_HORIZONTAL_IN_PARENT = CENTER_IN_PARENT;
    public static final int CENTER_VERTICAL_IN_PARENT = CENTER_IN_PARENT;
    private static final int VERB_COUNT = 22;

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
        }

        public void removeRule(int verb) {
            if (rules == null || verb < 0 || verb >= rules.length) return;
            rules[verb] = 0;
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

    private static int[] rulesOf(View child) {
        ViewGroup.LayoutParams p = child.getLayoutParams();
        return p instanceof LayoutParams ? ((LayoutParams) p).getRules() : null;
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

    private static View childById(ViewGroup parent, int id) {
        if (id <= 0) return null;
        int n = parent.getChildCount();
        for (int i = 0; i < n; i++) {
            View v = parent.getChildAt(i);
            if (v != null && v.getId() == id) return v;
        }
        return null;
    }

    /**
     * AOSP RelativeLayout.getRelatedView：锚点 GONE 时沿其规则链继续找可见锚点。
     * 兼容被锚点的布局根被切换为 GONE（例如登录页样式切换隐藏占位/提示）后，
     * 后续约束仍应落到链上下一个可见兄弟，而不是退化为原点。
     */
    private static View relatedView(ViewGroup parent, View child, int relation) {
        int id = ruleOf(child, relation);
        if (id == 0 || id == TRUE) return null;
        View v = childById(parent, id);
        int guard = 0;
        while (v != null && v.getVisibility() == View.GONE && guard++ < 64) {
            int nextId = ruleOf(v, relation);
            if (nextId == 0 || nextId == TRUE) return null;
            View next = childById(parent, nextId);
            if (next == v) return null;
            v = next;
        }
        if (v == null || v.getVisibility() == View.GONE) return null;
        return v;
    }

    private static int activeIndex(View[] kids, boolean[] active, View v) {
        if (v == null) return -1;
        for (int i = 0; i < kids.length; i++) {
            if (active[i] && kids[i] == v) return i;
        }
        return -1;
    }

    private static final int VALUE_UNSET = Integer.MIN_VALUE;

    /** AOSP RelativeLayout.getChildMeasureSpec：把已解出的起止边换算为子测量 spec。 */
    private static int childSpecWithEdges(int start, int end, int childSize,
                                          int startMargin, int endMargin,
                                          int padStart, int padEnd, int parentSpec) {
        final boolean hasStart = start != VALUE_UNSET;
        final boolean hasEnd = end != VALUE_UNSET;
        final int parentMode = MeasureSpec.getMode(parentSpec);
        final int parentSize = parentMode == MeasureSpec.UNSPECIFIED
                ? -1 : MeasureSpec.getSize(parentSpec);
        int tempStart = start;
        int tempEnd = end;
        if (tempStart == VALUE_UNSET) tempStart = padStart + startMargin;
        if (tempEnd == VALUE_UNSET) {
            if (parentSize >= 0) {
                tempEnd = parentSize - padEnd - endMargin;
            } else if (childSize == 0) {
                return MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            } else {
                tempEnd = tempStart;
            }
        }
        int maxAvailable = Math.max(0, tempEnd - tempStart);
        final boolean bothEdges = hasStart && hasEnd;
        if (bothEdges) {
            // AOSP RelativeLayout.getChildMeasureSpec：左右/上下两侧锚点都
            // 解出时，子项按两边界区间精确测量（layout_width=0dp +
            // alignParentLeft + toLeftOf 即利用此语义拉伸填满区间）。
            return MeasureSpec.makeMeasureSpec(maxAvailable, MeasureSpec.EXACTLY);
        }
        if (childSize >= 0) {
            // 单边界或无限定规则：保持声明尺寸。固定尺寸超过可用区间时
            // 截断为 AT_MOST(maxAvailable)，由子项在可用空间内自行收敛。
            if (childSize > maxAvailable) {
                return MeasureSpec.makeMeasureSpec(maxAvailable, MeasureSpec.AT_MOST);
            }
            return MeasureSpec.makeMeasureSpec(childSize, MeasureSpec.EXACTLY);
        } else if (childSize == ViewGroup.LayoutParams.MATCH_PARENT) {
            if (parentMode == MeasureSpec.UNSPECIFIED) {
                return MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            // 单边界 match_parent：wrap 父容器下收到 AT_MOST 自然尺寸，
            // 不得强行撑满父容器（否则 wrap_content 容器会被 match_parent
            // 背景子视图撑到整屏，遮住兄弟内容）；EXACTLY 父容器可撑满。
            final int mode = parentMode == MeasureSpec.EXACTLY
                    ? MeasureSpec.EXACTLY : MeasureSpec.AT_MOST;
            return MeasureSpec.makeMeasureSpec(maxAvailable, mode);
        } else {
            if (parentMode == MeasureSpec.UNSPECIFIED) {
                return MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            return MeasureSpec.makeMeasureSpec(maxAvailable, MeasureSpec.AT_MOST);
        }
    }

    private static boolean anyAnchorRule(LayoutParams lp, int... verbs) {
        for (int v : verbs) {
            if (lp.getRule(v) > 0) return true;
        }
        return false;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        final boolean isWrapW = widthMode != MeasureSpec.EXACTLY;
        final boolean isWrapH = heightMode != MeasureSpec.EXACTLY;
        final int myWidth = widthMode != MeasureSpec.UNSPECIFIED ? widthSize : -1;
        final int myHeight = heightMode != MeasureSpec.UNSPECIFIED ? heightSize : -1;
        final int padL = getPaddingLeft(), padT = getPaddingTop();
        final int padR = getPaddingRight(), padB = getPaddingBottom();
        final int padH = padL + padR, padV = padT + padB;
        final int count = getChildCount();
        if (count == 0) {
            setMeasuredDimension(resolveSize(padH, widthMeasureSpec),
                    resolveSize(padV, heightMeasureSpec));
            return;
        }

        final int UNSET = VALUE_UNSET;
        final View[] kids = new View[count];
        final LayoutParams[] lps = new LayoutParams[count];
        final int[] ws = new int[count], hs = new int[count];
        final int[] lx = new int[count], rx = new int[count];
        final int[] ty = new int[count], by = new int[count];
        final boolean[] active = new boolean[count];
        final boolean[] measuredOnce = new boolean[count];
        int visible = 0;

        for (int i = 0; i < count; i++) {
            lx[i] = rx[i] = ty[i] = by[i] = UNSET;
            View child = getChildAt(i);
            if (isGone(child)) continue;
            active[i] = true;
            visible++;
            kids[i] = child;
            ViewGroup.LayoutParams p = child.getLayoutParams();
            LayoutParams lp;
            if (p instanceof LayoutParams) {
                lp = (LayoutParams) p;
            } else {
                lp = new LayoutParams(p != null ? p
                        : new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                                                     ViewGroup.LayoutParams.WRAP_CONTENT));
            }
            lps[i] = lp;
            int wspec = getChildMeasureSpec(widthMeasureSpec,
                    padH + marginLeftOf(child) + marginRightOf(child), lp.width);
            int hspec = getChildMeasureSpec(heightMeasureSpec,
                    padV + marginTopOf(child) + marginBottomOf(child), lp.height);
            child.measure(wspec, hspec);
            ws[i] = child.getMeasuredWidth();
            hs[i] = child.getMeasuredHeight();
        }
        if (visible == 0) {
            setMeasuredDimension(resolveSize(padH, widthMeasureSpec),
                    resolveSize(padV, heightMeasureSpec));
            return;
        }

        // AOSP onMeasure 口径：先把相对规则解析为每项四条边，再按边界区间测量；
        // 双边界（如 BELOW + alignParentBottom）夹出精确尺寸，单边界 wrap 为
        // AT_MOST 自然尺寸。Rules 依赖兄弟节点，迭代到稳定（GONE 锚点沿链跳过）。
        final int maxPass = count * 4 + 16;
        for (int pass = 0; pass < maxPass; pass++) {
            boolean progress = false;
            for (int i = 0; i < count; i++) {
                if (!active[i]) continue;
                View c = kids[i];
                LayoutParams lp = lps[i];
                int lm = marginLeftOf(c), rm = marginRightOf(c);
                int tm = marginTopOf(c), bm = marginBottomOf(c);
                boolean changed = false;

                // ---- horizontal edges ----
                if (lx[i] == UNSET) {
                    int verb = lp.getRule(RIGHT_OF) != 0 ? RIGHT_OF : END_OF;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        lx[i] = padL + lm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && rx[ai] != UNSET) {
                            lx[i] = rx[ai] + marginRightOf(a) + lm; changed = true;
                        }
                    }
                }
                if (lx[i] == UNSET) {
                    int verb = lp.getRule(LEFT) != 0 ? LEFT : ALIGN_PARENT_START;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        lx[i] = padL + lm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && lx[ai] != UNSET) {
                            lx[i] = lx[ai] + lm; changed = true;
                        }
                    }
                }
                if (lx[i] == UNSET) {
                    int verb = lp.getRule(ALIGN_LEFT) != 0 ? ALIGN_LEFT : ALIGN_START;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        lx[i] = padL + lm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && lx[ai] != UNSET) {
                            lx[i] = lx[ai] + lm; changed = true;
                        }
                    }
                }
                if (rx[i] == UNSET) {
                    int verb = lp.getRule(LEFT_OF) != 0 ? LEFT_OF : START_OF;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        if (myWidth >= 0) { rx[i] = myWidth - padR - rm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && lx[ai] != UNSET) {
                            rx[i] = lx[ai] - marginLeftOf(a) - rm; changed = true;
                        }
                    }
                }
                if (rx[i] == UNSET) {
                    int verb = lp.getRule(RIGHT) != 0 ? RIGHT : ALIGN_PARENT_END;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        if (myWidth >= 0) { rx[i] = myWidth - padR - rm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && rx[ai] != UNSET) {
                            rx[i] = rx[ai] - rm; changed = true;
                        }
                    }
                }
                if (rx[i] == UNSET) {
                    int verb = lp.getRule(ALIGN_RIGHT) != 0 ? ALIGN_RIGHT : ALIGN_END;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        if (myWidth >= 0) { rx[i] = myWidth - padR - rm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && rx[ai] != UNSET) {
                            rx[i] = rx[ai] - rm; changed = true;
                        }
                    }
                }

                // ---- vertical edges ----
                if (ty[i] == UNSET) {
                    int rel = lp.getRule(BELOW);
                    if (rel == TRUE) {
                        ty[i] = padT + tm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, BELOW);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && by[ai] != UNSET) {
                            ty[i] = by[ai] + marginBottomOf(a) + tm; changed = true;
                        }
                    }
                }
                if (ty[i] == UNSET) {
                    int verb = lp.getRule(TOP) != 0 ? TOP : ALIGN_PARENT_TOP;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        ty[i] = padT + tm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && ty[ai] != UNSET) {
                            ty[i] = ty[ai] + tm; changed = true;
                        }
                    }
                }
                if (ty[i] == UNSET) {
                    int rel = lp.getRule(ALIGN_TOP);
                    if (rel == TRUE) {
                        ty[i] = padT + tm; changed = true;
                    } else if (rel != 0) {
                        View a = relatedView(this, c, ALIGN_TOP);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && ty[ai] != UNSET) {
                            ty[i] = ty[ai] + tm; changed = true;
                        }
                    }
                }
                if (by[i] == UNSET) {
                    int rel = lp.getRule(ABOVE);
                    if (rel == TRUE) {
                        if (myHeight >= 0) { by[i] = myHeight - padB - bm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, ABOVE);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && ty[ai] != UNSET) {
                            by[i] = ty[ai] - marginTopOf(a) - bm; changed = true;
                        }
                    }
                }
                if (by[i] == UNSET) {
                    int verb = lp.getRule(BOTTOM) != 0 ? BOTTOM : ALIGN_PARENT_BOTTOM;
                    int rel = lp.getRule(verb);
                    if (rel == TRUE) {
                        if (myHeight >= 0) { by[i] = myHeight - padB - bm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, verb);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && by[ai] != UNSET) {
                            by[i] = by[ai] - bm; changed = true;
                        }
                    }
                }
                if (by[i] == UNSET) {
                    int rel = lp.getRule(ALIGN_BOTTOM);
                    if (rel == TRUE) {
                        if (myHeight >= 0) { by[i] = myHeight - padB - bm; changed = true; }
                    } else if (rel != 0) {
                        View a = relatedView(this, c, ALIGN_BOTTOM);
                        int ai = activeIndex(kids, active, a);
                        if (ai >= 0 && by[ai] != UNSET) {
                            by[i] = by[ai] - bm; changed = true;
                        }
                    }
                }

                if (changed) progress = true;
                boolean pendingL = lx[i] == UNSET && anyAnchorRule(lp,
                        RIGHT_OF, END_OF, LEFT, ALIGN_PARENT_START, ALIGN_LEFT, ALIGN_START);
                boolean pendingR = rx[i] == UNSET && anyAnchorRule(lp,
                        LEFT_OF, START_OF, RIGHT, ALIGN_PARENT_END, ALIGN_RIGHT, ALIGN_END);
                boolean pendingT = ty[i] == UNSET && anyAnchorRule(lp,
                        BELOW, TOP, ALIGN_PARENT_TOP, ALIGN_TOP);
                boolean pendingB = by[i] == UNSET && anyAnchorRule(lp,
                        ABOVE, BOTTOM, ALIGN_PARENT_BOTTOM, ALIGN_BOTTOM);
                boolean needMeasure = !measuredOnce[i] || changed;
                if (!needMeasure) continue;
                int preLx = lx[i], preRx = rx[i], preTy = ty[i], preBy = by[i];
                int wspec = childSpecWithEdges(lx[i], rx[i], lp.width,
                        lm, rm, padL, padR, widthMeasureSpec);
                int hspec = childSpecWithEdges(ty[i], by[i], lp.height,
                        tm, bm, padT, padB, heightMeasureSpec);
                c.measure(wspec, hspec);
                measuredOnce[i] = true;
                progress = true;
                int nw = c.getMeasuredWidth();
                int nh = c.getMeasuredHeight();
                ws[i] = nw;
                hs[i] = nh;

                if (lx[i] == UNSET && rx[i] == UNSET) {
                    if (pendingL || pendingR) {
                        // 锚点边尚未解出：暂不写默认边，后续 pass 继续按规则解析。
                    } else if (lp.getRule(CENTER_IN_PARENT) == TRUE
                            || lp.getRule(CENTER_HORIZONTAL) == TRUE) {
                        if (!isWrapW && myWidth >= 0) {
                            lx[i] = (myWidth - nw) / 2;
                        } else {
                            lx[i] = padL + lm;
                        }
                        rx[i] = lx[i] + nw;
                    } else if (lp.getRule(ALIGN_PARENT_RIGHT) == TRUE && !isWrapW
                            && myWidth >= 0) {
                        lx[i] = myWidth - padR - rm - nw;
                        rx[i] = lx[i] + nw;
                    } else {
                        lx[i] = padL + lm;
                        rx[i] = lx[i] + nw;
                    }
                } else if (lx[i] == UNSET) {
                    if (!pendingL) lx[i] = rx[i] - nw;
                } else if (rx[i] == UNSET) {
                    if (!pendingR) rx[i] = lx[i] + nw;
                }

                if (ty[i] == UNSET && by[i] == UNSET) {
                    if (pendingT || pendingB) {
                        // 同上：等待垂直锚点边解析。
                    } else if (lp.getRule(CENTER_IN_PARENT) == TRUE
                            || lp.getRule(CENTER_VERTICAL) == TRUE) {
                        if (!isWrapH && myHeight >= 0) {
                            ty[i] = (myHeight - nh) / 2;
                        } else {
                            ty[i] = padT + tm;
                        }
                        by[i] = ty[i] + nh;
                    } else if (lp.getRule(ALIGN_PARENT_BOTTOM) == TRUE && !isWrapH
                            && myHeight >= 0) {
                        ty[i] = myHeight - padB - bm - nh;
                        by[i] = ty[i] + nh;
                    } else {
                        ty[i] = padT + tm;
                        by[i] = ty[i] + nh;
                    }
                } else if (ty[i] == UNSET) {
                    if (!pendingT) ty[i] = by[i] - nh;
                } else if (by[i] == UNSET) {
                    if (!pendingB) by[i] = ty[i] + nh;
                }
            }
            if (!progress) break;
        }

        // 未解出的锚点（缺失/GONE 链断）按 AOSP 退化：贴左/贴顶 + 当前测量尺寸。
        for (int i = 0; i < count; i++) {
            if (!active[i]) continue;
            if (lx[i] == UNSET && rx[i] == UNSET) {
                lx[i] = padL + marginLeftOf(kids[i]);
                rx[i] = lx[i] + ws[i];
            } else if (lx[i] == UNSET) {
                lx[i] = rx[i] - ws[i];
            } else if (rx[i] == UNSET) {
                rx[i] = lx[i] + ws[i];
            }
            if (ty[i] == UNSET && by[i] == UNSET) {
                ty[i] = padT + marginTopOf(kids[i]);
                by[i] = ty[i] + hs[i];
            } else if (ty[i] == UNSET) {
                ty[i] = by[i] - hs[i];
            } else if (by[i] == UNSET) {
                by[i] = ty[i] + hs[i];
            }
        }

        // wrap 内容尺寸：所有子项右边/下边（含 margin）的最大值 + 结束 padding。
        int maxRight = 0, maxBottom = 0;
        boolean hasRight = false, hasBottom = false;
        for (int i = 0; i < count; i++) {
            if (!active[i]) continue;
            if (rx[i] != UNSET) {
                int r = rx[i] + marginRightOf(kids[i]);
                if (!hasRight || r > maxRight) { maxRight = r; hasRight = true; }
            }
            if (by[i] != UNSET) {
                int bt = by[i] + marginBottomOf(kids[i]);
                if (!hasBottom || bt > maxBottom) { maxBottom = bt; hasBottom = true; }
            }
        }
        int width;
        if (isWrapW) {
            width = (hasRight ? maxRight : padL) + padR;
            width = Math.max(width, getSuggestedMinimumWidth());
            width = resolveSize(width, widthMeasureSpec);
        } else {
            width = widthSize;
        }
        int height;
        if (isWrapH) {
            height = (hasBottom ? maxBottom : padT) + padB;
            height = Math.max(height, getSuggestedMinimumHeight());
            height = resolveSize(height, heightMeasureSpec);
        } else {
            height = heightSize;
        }

        // AOSP wrap 尺寸二次校正：居中/贴右/贴底按最终尺寸重新摆放（不重测双边界）。
        if (isWrapW) {
            for (int i = 0; i < count; i++) {
                if (!active[i]) continue;
                LayoutParams lp = lps[i];
                if (lp.getRule(CENTER_IN_PARENT) == TRUE
                        || lp.getRule(CENTER_HORIZONTAL) == TRUE) {
                    int left = (width - ws[i]) / 2;
                    lx[i] = left;
                    rx[i] = left + ws[i];
                } else if (lp.getRule(ALIGN_PARENT_RIGHT) == TRUE
                        || lp.getRule(RIGHT) == TRUE) {
                    int right = width - padR - marginRightOf(kids[i]);
                    lx[i] = right - ws[i];
                    rx[i] = right;
                }
            }
        }
        if (isWrapH) {
            for (int i = 0; i < count; i++) {
                if (!active[i]) continue;
                LayoutParams lp = lps[i];
                if (lp.getRule(CENTER_IN_PARENT) == TRUE
                        || lp.getRule(CENTER_VERTICAL) == TRUE) {
                    int top = (height - hs[i]) / 2;
                    ty[i] = top;
                    by[i] = top + hs[i];
                } else if (lp.getRule(ALIGN_PARENT_BOTTOM) == TRUE
                        || lp.getRule(BOTTOM) == TRUE) {
                    int bottom = height - padB - marginBottomOf(kids[i]);
                    ty[i] = bottom - hs[i];
                    by[i] = bottom;
                }
            }
        }

        for (int i = 0; i < count; i++) {
            if (!active[i]) continue;
            LayoutParams lp = lps[i];
            int left = lx[i] != UNSET ? Math.max(0, lx[i]) : padL + marginLeftOf(kids[i]);
            int top = ty[i] != UNSET ? Math.max(0, ty[i]) : padT + marginTopOf(kids[i]);
            lp.left = left;
            lp.top = top;
            lp.right = left + ws[i];
            lp.bottom = top + hs[i];
        }
        setMeasuredDimension(width, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int right, int b) {
        final int count = getChildCount();
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (isGone(child)) continue;
            ViewGroup.LayoutParams p = child.getLayoutParams();
            if (p instanceof LayoutParams) {
                LayoutParams lp = (LayoutParams) p;
                int cw = lp.right - lp.left;
                int ch = lp.bottom - lp.top;
                if ((cw <= 0 || ch <= 0) && child.getMeasuredWidth() > 0) {
                    lp.left = 0;
                    lp.top = 0;
                    lp.right = child.getMeasuredWidth();
                    lp.bottom = child.getMeasuredHeight();
                }
                child.layout(lp.left, lp.top, lp.right, lp.bottom);
            } else {
                child.layout(0, 0, child.getMeasuredWidth(), child.getMeasuredHeight());
            }
        }
    }

    private static boolean hasHorizontalRule(View c) {
        return ruleOf(c, RIGHT_OF) != 0 || ruleOf(c, LEFT_OF) != 0
                || ruleOf(c, END_OF) != 0 || ruleOf(c, START_OF) != 0
                || ruleOf(c, ALIGN_LEFT) != 0 || ruleOf(c, ALIGN_RIGHT) != 0
                || ruleOf(c, ALIGN_START) != 0 || ruleOf(c, ALIGN_END) != 0
                || ruleOf(c, LEFT) != 0 || ruleOf(c, RIGHT) != 0;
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