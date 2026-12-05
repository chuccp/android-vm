package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

import java.util.Arrays;

public class RelativeLayout$LayoutParams extends ViewGroup.MarginLayoutParams {
    public static final int TRUE = -1;
    private final int[] rules = new int[22];
    public boolean alignWithParent;

    public RelativeLayout$LayoutParams(Context context, AttributeSet attrs) {
        this(0, 0);
    }
    public RelativeLayout$LayoutParams(int width, int height) {
        super(width, height);
        Arrays.fill(rules, 0);
    }
    public RelativeLayout$LayoutParams(ViewGroup.LayoutParams source) {
        super(source);
        Arrays.fill(rules, 0);
        copyRules(source);
    }
    public RelativeLayout$LayoutParams(ViewGroup.MarginLayoutParams source) {
        super(source);
        Arrays.fill(rules, 0);
        copyRules(source);
    }
    public RelativeLayout$LayoutParams(RelativeLayout$LayoutParams source) {
        super(source);
        System.arraycopy(source.rules, 0, rules, 0, rules.length);
        alignWithParent = source.alignWithParent;
    }

    public void addRule(int verb) {
        if (verb >= 0 && verb < rules.length) rules[verb] = TRUE;
    }
    public void addRule(int verb, int subject) {
        if (verb >= 0 && verb < rules.length) rules[verb] = subject;
    }
    public void removeRule(int verb) {
        if (verb >= 0 && verb < rules.length) rules[verb] = 0;
    }
    public int getRule(int verb) {
        return verb >= 0 && verb < rules.length ? rules[verb] : 0;
    }
    public int[] getRules() { return rules.clone(); }
    public String debug(String output) {
        return output + " rules=" + Arrays.toString(rules)
                + " alignWithParent=" + alignWithParent;
    }
    public void resolveLayoutDirection(int layoutDirection) {
        if (layoutDirection == 1) {
            swap(16, 17);
            swap(18, 19);
            swap(20, 21);
        }
    }
    private void swap(int startRule, int endRule) {
        int value = rules[startRule];
        rules[startRule] = rules[endRule];
        rules[endRule] = value;
    }
    private void copyRules(Object source) {
        if (source instanceof RelativeLayout$LayoutParams) {
            RelativeLayout$LayoutParams params = (RelativeLayout$LayoutParams) source;
            System.arraycopy(params.rules, 0, rules, 0, rules.length);
            alignWithParent = params.alignWithParent;
        }
    }
}
