package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

/** RelativeLayout helper exposing primary and secondary text rows. */
public class TwoLineListItem extends RelativeLayout {
    private TextView mText1;
    private TextView mText2;

    public TwoLineListItem(Context context) { this(context, null); }
    public TwoLineListItem(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public TwoLineListItem(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public TwoLineListItem(Context context, AttributeSet attrs, int defStyleAttr,
                           int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    @Override protected void onFinishInflate() {
        super.onFinishInflate();
        if (getChildCount() >= 2) {
            if (getChildAt(0) instanceof TextView) mText1 = (TextView) getChildAt(0);
            if (getChildAt(1) instanceof TextView) mText2 = (TextView) getChildAt(1);
        }
        if (mText1 == null) {
            mText1 = new TextView(getContext());
            mText1.setId(android.R.id.text1);
            addView(mText1, new RelativeLayout$LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        if (mText2 == null) {
            mText2 = new TextView(getContext());
            mText2.setId(android.R.id.text2);
            RelativeLayout$LayoutParams lp = new RelativeLayout$LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.addRule(BELOW, mText1.getId());
            addView(mText2, lp);
        }
    }

    public TextView getText1() { return mText1; }
    public TextView getText2() { return mText2; }
    @Override public CharSequence getAccessibilityClassName() { return TwoLineListItem.class.getName(); }
}
