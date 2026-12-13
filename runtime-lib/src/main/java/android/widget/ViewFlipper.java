package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.ViewFlipper（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ViewFlipper extends FrameLayout {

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
    private int mDisplayedChild;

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

    public void showNext() {
        if (getChildCount() > 0) mDisplayedChild = (mDisplayedChild + 1) % getChildCount();
    }

    public void showPrevious() {
        int count = getChildCount();
        if (count > 0) mDisplayedChild = (mDisplayedChild - 1 + count) % count;
    }

    public void setDisplayedChild(int whichChild) {
        mDisplayedChild = whichChild;
    }

    public int getDisplayedChild() {
        return mDisplayedChild;
    }

    public void setInAnimation(android.view.animation.Animation animation) {
    }

    public void setOutAnimation(android.view.animation.Animation animation) {
    }
}
