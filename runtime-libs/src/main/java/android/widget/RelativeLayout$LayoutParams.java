package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

/**
 * Binary-compatible top-level form for {@code RelativeLayout.LayoutParams}.
 */
public class RelativeLayout$LayoutParams extends ViewGroup.MarginLayoutParams {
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
    public static final int ALIGN_PARENT_LEFT = 9;
    public static final int ALIGN_PARENT_TOP = 10;
    public static final int ALIGN_PARENT_RIGHT = 11;
    public static final int ALIGN_PARENT_BOTTOM = 12;
    public static final int CENTER_IN_PARENT = 13;
    public static final int CENTER_HORIZONTAL = 14;
    public static final int CENTER_VERTICAL = 15;
    public static final int START_OF = 16;
    public static final int END_OF = 17;
    public static final int ALIGN_START = 18;
    public static final int ALIGN_END = 19;
    public static final int ALIGN_PARENT_START = 20;
    public static final int ALIGN_PARENT_END = 21;
    public static final int RULES_LENGTH = 22;

    private final int[] mRules = new int[RULES_LENGTH];

    public RelativeLayout$LayoutParams(Context c, AttributeSet attrs) {
        super(c, attrs);
    }

    public RelativeLayout$LayoutParams(int width, int height) {
        super(width, height);
    }

    public RelativeLayout$LayoutParams(ViewGroup.LayoutParams source) {
        super(source);
    }

    public RelativeLayout$LayoutParams(ViewGroup.MarginLayoutParams source) {
        super(source);
    }

    public RelativeLayout$LayoutParams(RelativeLayout$LayoutParams source) {
        super(source);
        System.arraycopy(source.mRules, 0, mRules, 0, mRules.length);
    }

    public void addRule(int verb) {
        addRule(verb, TRUE);
    }

    public void addRule(int verb, int subject) {
        checkVerb(verb);
        mRules[verb] = subject;
    }

    public void removeRule(int verb) {
        mRules[verb] = 0;
    }

    public int getRule(int verb) {
        checkVerb(verb);
        return mRules[verb];
    }

    public int[] getRules() {
        return mRules.clone();
    }

    boolean hasRule(int verb) {
        return mRules[verb] != 0;
    }

    private static void checkVerb(int verb) {
        if (verb < 0 || verb >= RULES_LENGTH) {
            throw new IllegalArgumentException("Invalid layout rule: " + verb);
        }
    }
}
