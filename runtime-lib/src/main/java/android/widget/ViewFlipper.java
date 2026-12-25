package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.animation.Animation;

/**
 * Guest 侧 android.widget.ViewFlipper（lib owner）。
 *
 * <p>AOSP 继承关系：{@code ViewFlipper extends ViewAnimator}。
 * 展示子项切换（{@link #showNext()} / {@link #showPrevious()} /
 * {@link #getCurrentView()} / showOnly / measure / layout）由
 * {@link ViewAnimator} 提供，本类只维护自动轮播参数。
 */
public class ViewFlipper extends ViewAnimator {

    public ViewFlipper(Context context) {
        super(context);
    }

    public ViewFlipper(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewFlipper(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewFlipper(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private int mFlipInterval = 3000;
    private boolean mAutoStart;
    private boolean mFlipping;

    public void setFlipInterval(int milliseconds) {
        mFlipInterval = milliseconds;
    }

    public int getFlipInterval() {
        return mFlipInterval;
    }

    public void setAutoStart(boolean autoStart) {
        mAutoStart = autoStart;
    }

    public boolean isAutoStart() {
        return mAutoStart;
    }

    public void startFlipping() {
        mFlipping = true;
    }

    public void stopFlipping() {
        mFlipping = false;
    }

    public boolean isFlipping() {
        return mFlipping;
    }

    public void setInAnimation(Animation animation) {
    }

    public void setOutAnimation(Animation animation) {
    }
}