package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.OverScroller（lib owner）。
 *
 * <p>滚动/回弹的运动学在这里给出 guest 纯 Java 实现（按时间线插值），
 * 不借宿主实现：ViewDragHelper / RecyclerView 等常驻持有它，缺类会让整条
 * 控件构造链炸成 NoClassDefFoundError。
 */
public class OverScroller {

    private int mStartX;
    private int mStartY;
    private int mFinalX;
    private int mFinalY;
    private int mCurrX;
    private int mCurrY;
    private long mStartTime;
    private int mDuration;
    private boolean mFinished = true;
    private float mFriction = 1.0f;

    public OverScroller(Context context) {
    }

    /**
     * AOSP 同形的插值器构造器。
     *
     * <p>必须是 {@code android.view.animation.Interpolator} 这个具体类型：
     * ViewDragHelper 以该类型实参调用 {@code <init>(Context;Interpolator;)V}，
     * 只声明 Object 版本会因签名不匹配抛 NoSuchMethodError，导致 AndroidX
     * DrawerLayout 构造链中断。
     */
    public OverScroller(Context context, android.view.animation.Interpolator interpolator) {
    }

    public OverScroller(Context context, android.view.animation.Interpolator interpolator,
                        boolean flywheel) {
    }

    /** 兼容既有调用面（部分壳代码按 Object 形参编译）。 */
    public OverScroller(Context context, Object interpolator) {
    }

    public OverScroller(Context context, Object interpolator, boolean flywheel) {
    }

    public final void setFriction(float friction) {
        mFriction = friction;
    }

    public final boolean isFinished() {
        return mFinished;
    }

    public final void forceFinished(boolean finished) {
        mFinished = finished;
    }

    public final int getCurrX() {
        return mCurrX;
    }

    public final int getCurrY() {
        return mCurrY;
    }

    public final int getStartX() {
        return mStartX;
    }

    public final int getStartY() {
        return mStartY;
    }

    public final int getFinalX() {
        return mFinalX;
    }

    public final int getFinalY() {
        return mFinalY;
    }

    public float getCurrVelocity() {
        return 0.0f;
    }

    public void startScroll(int startX, int startY, int dx, int dy) {
        startScroll(startX, startY, dx, dy, 250);
    }

    public void startScroll(int startX, int startY, int dx, int dy, int duration) {
        mStartX = startX;
        mStartY = startY;
        mCurrX = startX;
        mCurrY = startY;
        mFinalX = startX + dx;
        mFinalY = startY + dy;
        mStartTime = System.currentTimeMillis();
        mDuration = duration <= 0 ? 1 : duration;
        mFinished = false;
    }

    public void fling(int startX, int startY, int velocityX, int velocityY,
                      int minX, int maxX, int minY, int maxY) {
        mStartX = startX;
        mStartY = startY;
        mCurrX = startX;
        mCurrY = startY;
        mFinalX = velocityX > 0 ? maxX : minX;
        mFinalY = velocityY > 0 ? maxY : minY;
        mStartTime = System.currentTimeMillis();
        mDuration = 400;
        mFinished = false;
    }

    public void fling(int startX, int startY, int velocityX, int velocityY,
                      int minX, int maxX, int minY, int maxY, int overX, int overY) {
        fling(startX, startY, velocityX, velocityY, minX, maxX, minY, maxY);
    }

    public boolean springBack(int startX, int startY, int minX, int maxX, int minY, int maxY) {
        mCurrX = startX;
        mCurrY = startY;
        mFinished = true;
        return false;
    }

    public boolean computeScrollOffset() {
        if (mFinished) return false;
        long elapsed = System.currentTimeMillis() - mStartTime;
        if (elapsed >= mDuration) {
            mCurrX = mFinalX;
            mCurrY = mFinalY;
            mFinished = true;
            return true;
        }
        float t = (float) elapsed / (float) mDuration;
        mCurrX = mStartX + (int) ((mFinalX - mStartX) * t);
        mCurrY = mStartY + (int) ((mFinalY - mStartY) * t);
        return true;
    }

    public void abortAnimation() {
        mCurrX = mFinalX;
        mCurrY = mFinalY;
        mFinished = true;
    }

    public void notifyVerticalEdgeReached(int y, int currY, int overY) {
    }

    public void notifyHorizontalEdgeReached(int x, int currX, int overX) {
    }

    public int timePassed() {
        return (int) (System.currentTimeMillis() - mStartTime);
    }
}
