package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;
/**
 * Guest 侧 android.widget.RelativeLayout（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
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
                    System.arraycopy(source.rules, 0, rules, 0, Math.min(rules.length, source.rules.length));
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
